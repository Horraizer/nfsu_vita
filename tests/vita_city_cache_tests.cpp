#include "../vita/city_cache.h"

#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace nfsu::city_cache;
void check(bool ok,const char* error) {
    if(!ok)throw std::runtime_error(error);
}
using Bytes=nfsu::VitaRaceLoad::Bytes;
Word get(const unsigned char* src) {
    return Word(src[0])|(Word(src[1])<<8)|(Word(src[2])<<16)|(Word(src[3])<<24);
}
void round_trip(Session& session,const Path& name,const Key& key,const Chunks& src) {
    Index input{name,key.length,src},result;
    check(session.keep(key,input)&&session.bytes()<=Session::budget,"cache insertion");
    check(session.find(name,key,result)&&result.path==name&&result.length==key.length&&
          result.entries.size()==src.size(),"cache read");
    for(std::size_t i=0;i<src.size();++i) {
        const auto& a=src[i];
        const auto& b=result.entries[i];
        check(a.id==b.id&&a.at==b.at&&a.end==b.end&&a.mesh_hash==b.mesh_hash,"directory mismatch");
    }
}

void unit() {
    const Key key{80,2,3};
    const Chunks src{{0x80000000,8,72},{0x34035,16,24,14},{0x34035,32,40,14},
                     {0x134011,48,72,15},{1,80,80}};
    Session session;
    round_trip(session,"A",key,src);
    Index result;
    check(!Session{}.find("A",key,result),"shared across sessions");
    check(!session.find("B",key,result)&&!session.find("A",{81,2,3},result)&&
          !session.find("A",{80,3,3},result)&&!session.find("A",{80,2,4},result),"wrong source");
    auto damaged=src;
    damaged[2].at+=1;
    check(!session.keep(key,{"A",80,damaged}),"offset lost");
    damaged=src;damaged.pop_back();
    check(!session.keep(key,{"A",80,damaged}),"truncated city");
    check(session.find("A",key,result)&&result.entries.size()==src.size(),"discarded good entry");
    Chunks large;
    for(Word i=1;i<=65536;++i)large.push_back({1,i*8,i*8,0});
    const Key full{65536*8,2,3};
    round_trip(session,"C",full,large);
    round_trip(session,"D",full,large);
    check(!session.find("C",full,result),"budget eviction");
    for(unsigned i=0;i<8;++i)round_trip(session,std::to_string(i),key,src);
    std::string data(100000,'a');
    std::istringstream a(data);
    Key x{100000,0,0},y=x;
    data[50000]='b';
    std::istringstream b(data);
    check(sample(a,x)&&sample(b,y)&&x.samples!=y.samples,"missed middle sample");
    std::istringstream short_file(data.substr(0,20000));
    check(!sample(short_file,y),"partial sample");
}

// Independent recursive traversal of the original files, without seeking
// via the cache. Compare every offset and both kinds of embedded hash.
void walk(const Bytes& data,Chunks& out,std::size_t at,std::size_t end,unsigned depth) {
    check(depth<=16,"nesting");
    while(at<end) {
        check(end-at>=8,"chunk header");
        const auto id=get(&data[at]),size=get(&data[at+4]);
        at+=8;
        check(size<=end-at,"chunk size");
        Word hash=0;
        if(id==0x134011) {
            const auto aligned=(at+15)&~std::size_t(15);
            check(aligned+20<=at+size,"solid size");
            hash=get(&data[aligned+16]);
        }
        if(id==0x34035&&size>=8)hash=get(&data[at+4]);
        out.push_back({id,at,at+size,hash});
        if(id&0x80000000U)walk(data,out,at,at+size,depth+1);
        at+=size;
    }
}
void retail(const Path& root) {
    Session session;
    for(char region:std::string("ABCEX")) {
        const auto name=std::string("STREAML1R")+region+".BUN";
        const Path path=root/"Tracks"/name;
        const auto size=std::filesystem::file_size(path);
        check(size>=4096&&size<=128*1024*1024,"city size");
        Bytes data(static_cast<std::size_t>(size));
        std::ifstream file(path,std::ios::binary);
        Key key{static_cast<Word>(size),1,0};
        check(sample(file,key)&&file.seekg(0)&&file.read(reinterpret_cast<char*>(data.data()),data.size()),"read city");
        Chunks src;
        walk(data,src,0,size,0);
        round_trip(session,path,key,src);
        std::cout<<"PASS "<<name<<" entries="<<src.size()<<" cache_bytes="<<session.bytes()<<'\n';
    }
}
}
int main(int argc,char** argv) {
    try {
        unit();
        if(argc==2)retail(argv[1]);
        std::cout<<"PASS Vita city directory\n";
    } catch(const std::exception& e) {std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
