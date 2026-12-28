"""Tie executable race equations to all production uploads and shader states."""
import argparse
from struct import pack, unpack
from pathlib import Path


def block(source, token):
    start = source.index(token)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def check_sky(sky):
    # Model the actual rounded binary32 factor, multiply and add. Check
    # every byte combination against the integer formula, including alpha.
    def f32(x):
        return unpack('f', pack('f', x))[0]

    main = block(sky, 'void main(')
    assert 'layout (early_fragment_tests) in;' in sky
    assert 'floor(texture(baseTexture, uv) * 255.0 + 0.5)' in main
    assert 'clamp(floor(inColor * 255.0 + 0.5), 0.0, 255.0)' in main
    assert main.index('if (texel.a < float(frame.options.w)) discard;') < main.index(
        'min(vec4(255.0), floor(texel * vertex * (2.0 / 255.0) + 0.5))')
    scale = f32(2.0 / 255.0)
    for texel in range(256):
        for vertex in range(256):
            product = texel * vertex
            rounded = int(f32(f32(product * scale) + 0.5))
            assert min(255, rounded) == min(255, (2 * product + 127) // 255)


def check(shaders, renderer):
    branches = []
    for index, shader in enumerate(shaders):
        world_branch = block(shader, 'if (material.fallback.w == 6.0)')
        world = world_branch if index == 0 else block(shader, 'void shadeWorldDiffuse(')
        assert world.count('ordinary_world_channel(sampled.') == 3
        for lane, stored in [('r','b'),('g','g'),('b','r')]:
            assert f'ordinary_world_channel(sampled.{lane}, inColor.{stored})' in world
        texel_alpha = 'texel.a' if index == 0 else 'texel_alpha'
        assert f'float(race_effect_alpha({texel_alpha}, material.alpha.x)) / 255.0' in world
        assert 'return;' in world_branch
        assert 'return texel * vertex * 2.0;' in block(shader, 'float ordinary_world_channel(')
        assert shader.index(world_branch) < shader.index('vec3 normal = cross')
        if index == 0:
            assert shader.index('if (texel.a < frame.options.w)') < shader.index(world_branch)
        else:
            assert 'shadeWorldDiffuse(sampled,texel.a);' in world_branch
            specialized = block(shader, 'void raceWorldMain(')
            assert 'shadeWorldDiffuse(sampled,uint(sampled.a*255.0+0.5));' in specialized
            assert 'shadeWorldReflect();' in specialized
        branch = block(shader, 'if (race_fast)')
        branches.append(branch)
        assert branch.count('race_effect_channel(') == 3
        assert 'race_effect_alpha(texel.a, material.alpha.x)' in branch
        assert 'material.environment_color.rgb : inColor.rgb * 255.0' in branch
        assert 'frame.options.y != 0u || material.environment_range.w > 0.5' in branch
        assert 'bool race_fast = material.fallback.w == 4.0 || material.fallback.w == 5.0;' in shader
        early = block(shader, 'if (race_fast && (material.fallback.w == 4.0 || (frame.options.z & 1u) == 0u))')
        assert 'uint shade = 256u;' in early and 'return;' in early
        assert early.count('race_effect_channel(') == 3
        assert early[early.index('        bool modulate ='):] == branch[branch.index('        bool modulate ='):]
        assert shader.count('dFdx(inWorld)') == 1 and shader.count('dFdy(inWorld)') == 1
        for operation in ('vec3 normal = cross(dFdx(inWorld), dFdy(inWorld));',
                          'bool has_normal = dot(normal, normal) > 0.0;',
                          'normal = normalize(normal);',
                          'if (dot(normal, to_eye) < 0.0)', 'normal = -normal;'):
            assert operation in shader
        shade = block(shader, 'if ((frame.options.z & 1u)')
        assert '(material.fallback.w < 1.5 || material.fallback.w == 5.0) && material.environment_range.w < 0.5)' in shade
        assert 'float k = 0.35 + 0.65 * max(0.0, dot(normal, frame.light.xyz));' in shade
        assert 'shade = uint(floor(clamp(k, 0.0, 1.0) * 256.0 + 0.5));' in shade
        assert shader.index(early) < shader.index('vec3 normal = cross') < shader.index(shade) < shader.index(branch) < shader.index('float vdotn = 0.01;')
        assert shader.index('if (frame.options.x != 0u)') < shader.index('uvec4 texel =') < shader.index(branch)
        assert shader.index('material.environment_min.w>0.5') < shader.index(branch)
        if index == 0:
            assert shader.index('if (texel.a < frame.options.w)') < shader.index(branch)
            assert shader.index('if (material.alpha.w == 4.0)') < shader.index(branch)
    assert branches[0] == branches[1]
    upload = block(renderer, 'bool write_uniforms(')
    assert 'source.frontend_light_enabled ? draw.material :' in upload
    assert 'race_effect_gpu_material(draw,draw.material)' in upload
    assert 'else if(!source.frontend_light_enabled)' in upload
    assert 'race_effect_gpu_material(view.definition,view.material)' in upload
    assert 'const auto index = i - first_dynamic;' in upload
    assert 'data + (2+2*index)*256' in upload
    static = block(renderer, 'bool prepare_static_commands(')
    assert 'source.frontend_light_enabled ? draw.material :' in static
    assert 'race_effect_gpu_material(draw,draw.material)' in static
    assert 'commands->frame' not in static
    visible = block(renderer, 'bool prepare_visible_commands(')
    assert 'race_effect_no_output' not in visible
    assert 'static_alpha_cutoff[slot] == commands->frame.options[3]' in visible
    assert 'if (unchanged) return true;' in visible
    assert 'static_uniforms.getGpuAddr() + (static_instances+index)*256' in visible
    assert 'race_world_available && commands->frame.options[3] == 0' in visible
    # World, receiver, foliage and generic stages may share a mesh and
    # pipeline. Validate the actual selected program at both boundaries.
    assert 'if(!world_available || !world_draw(d))return nullptr;' in visible
    assert 'if(leaf(d))return &foliage;' in visible
    assert 'if(race_stages_ready && d.material.uv_animation[3]==0)' in visible
    assert 'return d.material.fallback[3]==6 ? &race_diffuse : &race_receiver;' in visible
    assert visible.index('if(leaf(d))') < visible.index('return d.material.fallback[3]') < visible.index('return &race_world;')
    assert visible.index('auto* stage=world_stage(*definition);') < visible.index(
        'if(previous_world!=stage)previous=nullptr;') < visible.index(
        'previous_world=stage;') < visible.index('previous, stage);')
    assert renderer.index('auto* lamp=glow_stage(view);') < renderer.index(
        'previous_glow==lamp?previous_light:nullptr,lamp);') < renderer.index(
        'previous_glow=lamp;') < renderer.index('previous_light=&view.definition;')
    loop = renderer[renderer.index('const auto first_dynamic = package ?', renderer.index('bool record_frame(')):]
    loop = loop[:loop.index('cmd.barrier(DkBarrier_Fragments, 0);')]
    skip = 'if(!frontend && !commands->frontend_light_enabled && race_effect_no_output(view))continue;'
    assert loop.index('const auto index = i - first_dynamic;') < loop.index(skip) < loop.index('emit_draw(cmd, view.definition') < loop.index('previous_dynamic = &view.definition;')
    assert 'previous_dynamic = &view.definition;' not in loop[:loop.index(skip)]
    assert loop.index('previous_stage==stage?previous_dynamic:nullptr,stage,') < loop.index(
        'previous_stage=stage;') < loop.index('previous_dynamic = &view.definition;')
    # An incremental cube update must not erase the other five faces.
    begin = renderer.index('const bool clear_atlas=')
    assert '!commands->race_environment || !cube_initialized[camera] ||' in renderer[begin:]
    assert 'commands->cube_face_mask==63U;' in renderer[begin:renderer.index('if(clear_atlas)', begin)]
    assert renderer.index('if(clear_atlas)', begin) < renderer.index(
        'if(!(commands->cube_face_mask & (1U<<face)))continue;', begin) < renderer.index(
        'if(!clear_atlas){cmd.clearColor(', begin)
    assert 'race_stages_ready ? &race_hud : &textured_opaque' in renderer
    assert 'additive?&frontend_fragment:hud' in renderer
    assert 'raceHudMain();' in block(shaders[1], 'if ((frame.options.z & 1024u)')
    # The copy is indexed by framebuffer pixel, including split viewport offsets.
    history = renderer[renderer.index('const auto layout=compressed_target("light streak history"'):]
    assert 'scene_target.width,scene_target.height' in history[:history.index(';')]
    # Keep reflected command counts/slots unchanged; specialize material only.
    assert 'reflected+(2+2*i)*256, &material, sizeof material' in upload
    assert 'race_effect_no_output' not in upload


p = argparse.ArgumentParser()
p.add_argument('--root', required=True, type=Path)
root = p.parse_args().root
shaders = [(root / 'shaders' / name).read_text() for name in ('textured.frag.glsl', 'textured_opaque.frag.glsl')]
renderer = (root / 'switch/deko_renderer.cpp').read_text()
check_sky((root / 'shaders/sky.frag.glsl').read_text())
copy = (root / 'switch/postprocess_shaders/streak_copy.frag.glsl').read_text()
assert 'texelFetch(historyTexture,ivec2(gl_FragCoord.xy),0).rgb' in copy
check(shaders, renderer)
for name, old, new, shader_mutation in [
    ('world original factor lost', 'return texel * vertex * 2.0;', 'return texel * vertex;', True),
    ('world authored color lost', 'ordinary_world_channel(sampled.r, inColor.b)', 'ordinary_world_channel(sampled.r, 1.0)', True),
    ('world native D3DCOLOR swizzle lost', 'ordinary_world_channel(sampled.r, inColor.b)', 'ordinary_world_channel(sampled.r, inColor.r)', True),
    ('alpha rounding bypass', 'race_effect_alpha(texel.a, material.alpha.x)', 'texel.a', True),
    ('vertex-color override', 'frame.options.y != 0u || material.environment_range.w > 0.5', 'true', True),
    ('flat lighting removed', 'normal = normalize(normal);', 'normal = vec3(0);', True),
    ('flat path bypass', 'race_fast && (material.fallback.w == 4.0 || (frame.options.z & 1u) == 0u)', 'race_fast', True),
    ('static frame dependence', 'const auto material=source.frontend_light_enabled ? draw.material :', 'const auto material=commands->frame.options[2] ? draw.material :', False),
    ('dynamic upload bypass', 'race_effect_gpu_material(view.definition,view.material)', 'view.material', False),
    ('stale skipped state', 'if(!frontend && !commands->frontend_light_enabled && race_effect_no_output(view))continue;', 'previous_dynamic = &view.definition; if(!frontend && !commands->frontend_light_enabled && race_effect_no_output(view))continue;', False),
    ('uniform compaction', 'const auto index = i - first_dynamic;', 'const auto index = 0;', False),
    ('static cutoff cache removed', 'static_alpha_cutoff[slot] == commands->frame.options[3]', 'true', False),
    ('world shader ignores cutoff', 'race_world_available && commands->frame.options[3] == 0', 'race_world_available', False),
    ('world shader transition keeps stale binding', 'previous_world!=stage', 'false', False),
    ('foliage shader transition keeps stale binding', 'previous_world=stage;', '', False),
    ('foliage binds world shader', 'if(leaf(d))return &foliage;', '', False),
    ('animated UV bypass', 'race_stages_ready && d.material.uv_animation[3]==0', 'race_stages_ready', False),
    ('water receiver loses reflection', '&race_diffuse : &race_receiver', '&race_diffuse : &race_diffuse', False),
    ('stale light program', 'previous_glow==lamp?previous_light:nullptr', 'previous_light', False),
    ('missed light stage update', 'previous_glow=lamp;', '', False),
    ('erase retained cube faces', 'commands->cube_face_mask==63U', 'true', False),
    ('partial cube clear skipped', 'if(!clear_atlas)', 'if(false)', False),
    ('HUD replaces shared overlays', 'additive?&frontend_fragment:hud', 'hud', False),
    ('resized light history', 'scene_target.width,scene_target.height', 'view.width,view.height', False),
    ('missed main stage update', 'previous_stage=stage;', '', False),
    ('stale main program', 'previous_stage==stage?previous_dynamic:nullptr', 'previous_dynamic', False),
]:
    try:
        check([s.replace(old, new, 1) for s in shaders] if shader_mutation else shaders,
              renderer if shader_mutation else renderer.replace(old, new))
    except (AssertionError, ValueError):
        print('PASS negative control: ' + name)
    else:
        raise AssertionError('negative control accepted: ' + name)
print('PASS production race shader, static reuse, dynamic/reflection uploads and stable emission; not hardware execution')
