#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/shacccg.h>
#include <psp2/io/stat.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

unsigned int _newlib_heap_size_user=48*1024*1024;
static SceShaccCgSourceFile input;
static SceShaccCgSourceFile *open_source(const char *name,const SceShaccCgSourceLocation *location,
    const SceShaccCgCompileOptions *options,const char **error) { return &input; }
static void build(FILE *log,const char *name,const char *text,int stage){
    SceShaccCgCallbackList callbacks;
    SceShaccCgCompileOptions opt;
    sceShaccCgInitializeCompileOptions(&opt);
    sceShaccCgInitializeCallbackList(&callbacks,SCE_SHACCCG_TRIVIAL);
    callbacks.openFile=open_source;
    input.fileName=name; input.text=text; input.size=strlen(text);
    opt.entryFunctionName="main"; opt.mainSourceFile=name; opt.targetProfile=stage;
    opt.optimizationLevel=3;opt.useFx=1;
    const SceShaccCgCompileOutput *res=sceShaccCgCompileProgram(&opt,&callbacks,0);
    if(!res){fprintf(log,"no output\n");return;}
    for(int i=0;i<res->diagnosticCount;i++) {
        const SceShaccCgDiagnosticMessage *m=res->diagnostics+i;
        fprintf(log,"diag %d %s\n",m->location?(int)m->location->lineNumber:0,m->message);
    }
    if(res->programData&&res->programSize>0){
        char filename[96];
        snprintf(filename,sizeof filename,"ux0:data/nfsu/vita-%s.gxp",name);
        FILE *f=fopen(filename,"wb");int n=f?(int)fwrite(res->programData,1,res->programSize,f):0;
        if(f)fclose(f);
        fprintf(log,"built %s %d/%d\n",name,n,(int)res->programSize);
    }
    sceShaccCgDestroyCompileOutput(res);fflush(log);
}
static int run(SceSize n,void *arg){
    sceIoMkdir("ux0:data",0777);sceIoMkdir("ux0:data/nfsu",0777);
    FILE *log=fopen("ux0:data/nfsu/vita-gxp.log","w"); if(!log)return 1;
    fprintf(log,"compile %s\n","vita");fflush(log);
    const char *paths[]={"ur0:data/libshacccg.suprx","ur0:data/external/libshacccg.suprx","ux0:data/libshacccg.suprx"};
    int m=-1;
    for(int i=0;i<3&&m<0;i++){
        SceIoStat st;
        int r=sceIoGetstat(paths[i],&st);
        fprintf(log,"load %d stat=%08x\n",i,r);fflush(log);if(r>=0)m=sceKernelLoadStartModule(paths[i],0,NULL,0,NULL,NULL);
        fprintf(log,"library %d stat=%08x load=%08x\n",i,r,m);fflush(log);
    }
    if(m>=0) {
        int init=sceShaccCgSetDefaultAllocator(malloc,free);fprintf(log,"init %d\n",init);fflush(log);
        #include "sources.inc"
        sceShaccCgReleaseCompiler();
    }
    fprintf(log,"complete\n");fclose(log);
    return 0;
}
int main(void) {
    int t=sceKernelCreateThread("Compile",run,0x10000100,2*1024*1024,0,0,NULL),rc=1;
    if(t>=0&&sceKernelStartThread(t,0,NULL)>=0)sceKernelWaitThreadEnd(t,&rc,NULL);
    if(t>=0)sceKernelDeleteThread(t);
    return rc;
}
