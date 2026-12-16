// Generated mining-only PEC-Pair; core loop retained from PEC-Pair.
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
// Shared input, result contract and measurement only. No shared mining engine.
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <sys/resource.h>

namespace opp {
using Pos = uint32_t;
using Rank = std::vector<int>;
struct Row { Pos start, length, support; };
struct Results {
    std::vector<Row> rows;
    uint64_t support_sum = 0;
    void add(size_t start, size_t length, size_t support) {
        if (!support || start > UINT32_MAX || length > UINT32_MAX || support > UINT32_MAX)
            throw std::runtime_error("result exceeds 32-bit representation");
        rows.push_back({Pos(start), Pos(length), Pos(support)});
        support_sum += support;
    }
};
inline double clock_s() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline double peak_mib() {
    struct rusage r{};
    if (getrusage(RUSAGE_SELF, &r)) throw std::runtime_error("getrusage failed");
#ifdef __APPLE__
    return double(r.ru_maxrss) / 1048576.0;
#else
    return double(r.ru_maxrss) / 1024.0;
#endif
}
inline std::vector<double> read(const std::string& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("cannot open input: " + path);
    auto end = f.tellg();
    if (end < 0) throw std::runtime_error("cannot determine input size");
    size_t bytes = size_t(end);
    f.seekg(0);
    std::vector<double> x;
    if (path.size() >= 4 && path.substr(path.size()-4) == ".f64") {
        uint16_t one = 1;
        if (*reinterpret_cast<unsigned char*>(&one) != 1)
            throw std::runtime_error(".f64 requires a little-endian host");
        if (bytes % 8) throw std::runtime_error("truncated .f64 input");
        x.resize(bytes/8);
        if (bytes && !f.read(reinterpret_cast<char*>(x.data()), bytes))
            throw std::runtime_error("short input read");
    } else {
        std::string s(bytes, '\0');
        if (bytes && !f.read(s.data(), bytes)) throw std::runtime_error("short input read");
        const char* p = s.c_str();
        while (*p) {
            while (*p && (std::isspace(static_cast<unsigned char>(*p)) || *p == ',')) ++p;
            if (!*p) break;
            char* q;
            errno = 0;
            double v = std::strtod(p, &q);
            if (q == p || (*q && !std::isspace(static_cast<unsigned char>(*q)) && *q != ','))
                throw std::runtime_error("invalid input token");
            x.push_back(v); p = q;
        }
    }
    if (x.size() > size_t((INT32_MAX-1)/2))
        throw std::runtime_error("input exceeds common OPST position/terminator limit");
    for (double v : x) if (!std::isfinite(v)) throw std::runtime_error("non-finite input");
    return x;
}
template<class It> Rank order(It begin, It end) {
    using V = typename std::iterator_traits<It>::value_type;
    std::vector<V> values(begin, end), sorted = values;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    Rank result; result.reserve(values.size());
    for (auto v : values) result.push_back(int(std::lower_bound(sorted.begin(), sorted.end(), v)-sorted.begin())+1);
    return result;
}
struct RankHash {
    size_t operator()(const Rank& r) const {
        uint64_t h = 1469598103934665603ULL;
        for (int v : r) { h ^= uint32_t(v); h *= 1099511628211ULL; }
        return h;
    }
};
inline int relation(double a, double b) { return (a > b) - (a < b); }
inline void export_patterns(const std::string& path, const std::vector<double>& x, const Results& result) {
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) throw std::runtime_error("cannot open pattern output");
    for (auto row : result.rows) {
        Rank r = order(x.begin()+row.start, x.begin()+row.start+row.length);
        std::fputc('[', f);
        for (size_t i=0; i<r.size(); ++i) std::fprintf(f, "%s%d", i ? "," : "", r[i]);
        std::fprintf(f, "]\t%u\n", row.support);
    }
    bool bad = std::ferror(f);
    if (std::fclose(f) || bad) throw std::runtime_error("pattern output failed");
}
template<class Kernel> int run(int argc, char** argv, const char* name, Kernel kernel) {
    try {
        if (argc < 3) throw std::runtime_error("usage: PROGRAM INPUT MINSUP [--output FILE]");
        char* stop;
        errno = 0;
        long t = std::strtol(argv[2], &stop, 10);
        if (errno || stop == argv[2] || *stop || t < 1 || t > INT32_MAX)
            throw std::runtime_error("minsup must be a positive 32-bit integer");
        std::string output;
        for (int i=3; i<argc; ++i) {
            if (std::string(argv[i]) == "--output" && i+1 < argc) output = argv[++i];
            else throw std::runtime_error("only frequent mining is supported; unknown option");
        }
        if (output == argv[1]) throw std::runtime_error("output must differ from input");
        double begin = clock_s();
        auto x = read(argv[1]);
        double loaded = clock_s();
        Results result;
        if (x.size() >= size_t(t)) {
            result.add(0, 1, x.size());
            kernel(x, int(t), result);
        }
        double mined = clock_s();
        double peak = peak_mib(); // Capture before optional serialization.
        if (!output.empty()) export_patterns(output, x, result);
        double exported = clock_s();
        std::printf("{\"algorithm\":\"%s\",\"semantics\":\"op-with-ties\",\"n\":%zu,\"minsup\":%ld,"
                    "\"min_length\":1,\"frequent\":%zu,\"support_sum\":%llu,\"read_s\":%.9f,"
                    "\"mining_s\":%.9f,\"export_s\":%.9f,\"peak_memory_mib\":%.6f}\n",
                    name, x.size(), t, result.rows.size(), (unsigned long long)result.support_sum,
                    loaded-begin, mined-loaded, exported-mined, peak);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", name, e.what()); return 2;
    }
}
}
// PEC-Pair: prefix-suffix-relation counting and pattern fusion.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec+t.tv_nsec*1e-9; }
static void *xm(size_t b){ void *p = malloc(b?b:1); if(!p){fprintf(stderr,"oom\n");exit(3);} return p; }
static void *xc(size_t n,size_t s){ void *p = calloc(n?n:1,s); if(!p){fprintf(stderr,"oom\n");exit(3);} return p; }

typedef struct {
    int k; int32_t m;
    int32_t *sup, *parent, *suffix, *slot, *first_end;
    int32_t *lt, *r1, *D; uint8_t *eq, *ft;
    int32_t *ranks;
} Level;

static void free_props(Level *l){ free(l->lt); free(l->r1); free(l->D); free(l->eq); free(l->ft); l->lt=l->r1=l->D=NULL; l->eq=l->ft=NULL; }

static int32_t *nidv_, *sp_idx, *sp_tmp, *ufe, *ucnt; static long sp_nu;

static uint64_t pair_key(int32_t p,int32_t q,int C,int32_t m){
    return (((uint64_t)(p-1)*(uint64_t)m+(uint64_t)(q-1))*3)+(uint64_t)(C+1);
}
static const uint64_t *sort_keys64;
static int compare_keys64(const void *a,const void *b){
    uint64_t x=sort_keys64[*(const int32_t*)a], y=sort_keys64[*(const int32_t*)b];
    return (x>y)-(x<y);
}
static void sort_indices64(const uint64_t *keys,long c){
    for(long i=0;i<c;i++) sp_idx[i]=(int32_t)i;
    if(c<8192){sort_keys64=keys;qsort(sp_idx,c,sizeof(*sp_idx),compare_keys64);return;}
    static long count[65536];
    for(int pass=0;pass<4;pass++){
        int shift=pass*16;memset(count,0,sizeof(count));
        for(long i=0;i<c;i++) count[(keys[sp_idx[i]]>>shift)&65535]++;
        long sum=0;
        for(int b=0;b<65536;b++){long n=count[b];count[b]=sum;sum+=n;}
        for(long i=0;i<c;i++){
            int32_t v=sp_idx[i];sp_tmp[count[(keys[v]>>shift)&65535]++]=v;
        }
        int32_t *tmp=sp_idx;sp_idx=sp_tmp;sp_tmp=tmp;
    }
}

static int32_t *allocate_ranks(int32_t count,int length){
    if((size_t)count>SIZE_MAX/sizeof(int32_t)/(size_t)length){
        fprintf(stderr,"pattern storage overflow\n");exit(4);
    }
    return static_cast<int32_t *>(xm((size_t)count*(size_t)length*sizeof(int32_t)));
}

static void fuse_patterns(const int32_t *p,const int32_t *q,int k,int C,int32_t *r){

    int last=q[k-1];

    for(int i=0;i<k-1;i++) if(q[i]==last){
        memcpy(r,p,(size_t)k*sizeof(*r));r[k]=p[i+1];return;
    }

    if(C==0){memcpy(r,p,(size_t)k*sizeof(*r));r[k]=p[0];return;}

    int first_unique=1;
    for(int i=1;i<k;i++) if(p[i]==p[0]){first_unique=0;break;}
    int rank=last+(first_unique&&C<0);
    for(int i=0;i<k;i++) r[i]=p[i]+(p[i]>=rank);
    r[k]=rank;
}
static uint32_t materialize_pattern(Level *l,int id,const Level *pl,int32_t p,int32_t q,
                               int C,int strict){
    int k=pl->k;
    int32_t *r=l->ranks+(size_t)id*(size_t)(k+1);
    fuse_patterns(pl->ranks+(size_t)(p-1)*k,
            pl->ranks+(size_t)(q-1)*k,k,C,r);

    int D=0,first_tied=0,last_tied=0;
    for(int i=0;i<=k;i++){
        if(r[i]>D)D=r[i];
        if(i&&r[i]==r[0])first_tied=1;
        if(i<k&&r[i]==r[k])last_tied=1;
    }
    l->lt[id]=r[k]-1;l->eq[id]=(uint8_t)last_tied;
    l->r1[id]=r[0];l->ft[id]=(uint8_t)first_tied;l->D[id]=D;
    return strict?(uint32_t)l->lt[id]:(uint32_t)(2*l->lt[id]+last_tied);
}


static void mine(const std::vector<double>& input,int tau,opp::Results& result) {
    const double *x=input.data(); long n=(long)input.size(); int strict=0;
    int32_t *ends = static_cast<decltype(ends)>(xm(n*4)), *ids = static_cast<decltype(ids)>(xm(n*4));
    uint64_t *pair_keys = static_cast<decltype(pair_keys)>(xm((size_t)n*sizeof(*pair_keys))), *unique_pair_keys = static_cast<decltype(unique_pair_keys)>(xm((size_t)n*sizeof(*unique_pair_keys)));
     nidv_ = static_cast<decltype(nidv_)>(xm(n*4)); sp_idx = static_cast<decltype(sp_idx)>(xm(n*4)); sp_tmp = static_cast<decltype(sp_tmp)>(xm(n*4));  ucnt = static_cast<decltype(ucnt)>(xm(n*4));  ufe = static_cast<decltype(ufe)>(xm(n*4));
    int cap=64, L=0; Level *lv = static_cast<decltype(lv)>(xc(cap,sizeof(Level)));

    // Length-2 seeds.
    long cu=0,cd=0,ce=0;
    for(long i=1;i<n;i++){ if(x[i]>x[i-1]) cu++; else if(x[i]<x[i-1]) cd++; else ce++; }
    if(strict) ce=0;
    int idu=0,idd=0,ide=0,m=0;
    if(cu>=tau) idu=++m; if(cd>=tau) idd=++m; if(ce>=tau) ide=++m;
    long a=0;
    for(long i=1;i<n;i++){ int id = x[i]>x[i-1]?idu:(x[i]<x[i-1]?idd:(strict?0:ide));
        if(id){ ends[a]=(int32_t)i; ids[a]=id; a++; } }
    if(m){
        Level *l=&lv[L++]; l->k=2; l->m=m;
        l->sup = static_cast<decltype(l->sup)>(xm(m*4)); l->parent = static_cast<decltype(l->parent)>(xc(m,4)); l->suffix = static_cast<decltype(l->suffix)>(xc(m,4)); l->slot = static_cast<decltype(l->slot)>(xc(m,4)); l->first_end = static_cast<decltype(l->first_end)>(xm(m*4));
        l->lt = static_cast<decltype(l->lt)>(xm(m*4)); l->r1 = static_cast<decltype(l->r1)>(xm(m*4)); l->D = static_cast<decltype(l->D)>(xm(m*4)); l->eq = static_cast<decltype(l->eq)>(xm(m)); l->ft = static_cast<decltype(l->ft)>(xm(m));
        if(idu){ int j=idu-1; l->sup[j]=cu; l->lt[j]=1; l->eq[j]=0; l->r1[j]=1; l->ft[j]=0; l->D[j]=2; }
        if(idd){ int j=idd-1; l->sup[j]=cd; l->lt[j]=0; l->eq[j]=0; l->r1[j]=2; l->ft[j]=0; l->D[j]=2; }
        if(ide){ int j=ide-1; l->sup[j]=ce; l->lt[j]=0; l->eq[j]=1; l->r1[j]=1; l->ft[j]=1; l->D[j]=1; }
        for(int j=0;j<m;j++) l->first_end[j]=-1;
        for(long t=0;t<a;t++) if(l->first_end[ids[t]-1]<0) l->first_end[ids[t]-1]=ends[t];
        l->ranks=allocate_ranks(m,2);
        for(int j=0;j<m;j++){l->ranks[2*j]=l->r1[j];l->ranks[2*j+1]=l->lt[j]+1;}
    }
    int64_t total_work=a;

    // Level expansion.
    int k=2; int32_t *cnt=NULL, *fe=NULL; size_t ccap=0;
    while(m>0 && a>1){
        Level *pl=&lv[L-1];
        size_t W=strict?(size_t)k+1:(size_t)2*k+1, space=(size_t)m*W;
        if(space>UINT32_MAX-1){fprintf(stderr,"key space overflow\n");throw std::runtime_error("PEC key space overflow");}
        uint64_t count_space=(uint64_t)m*(uint64_t)m*3;

        int sparse=count_space>(uint64_t)4*(uint64_t)a+4096;
        if(!sparse){
            size_t size=(size_t)count_space;
            if(size>ccap){free(cnt);free(fe);cnt = static_cast<decltype(cnt)>(xm(size*4));fe = static_cast<decltype(fe)>(xm(size*4));ccap=size;}
            memset(cnt,0,size*4);
        }
        long c=0;
        for(long j=0;j+1<a;j++){
            int32_t e=ends[j+1];if(e!=ends[j]+1)continue;
            double xs=x[e-k],xe=x[e];
            if(strict&&xs==xe)continue;
            int32_t p=ids[j],q=ids[j+1];

            int C=(xs>xe)-(xs<xe);
            uint64_t key=pair_key(p,q,C,m);
            pair_keys[c]=key;
            ends[c]=e;c++;
            if(!sparse){if(cnt[key]++==0){fe[key]=e;}}
        }
        total_work+=c;
        int m_new=0;
        if(sparse){
            sort_indices64(pair_keys,c);
            long nu=0;
            for(long t=0;t<c;){
                long r=t;
                uint64_t kk=pair_keys[sp_idx[t]];
                while(r<c&&pair_keys[sp_idx[r]]==kk)r++;
                long first=t;
                for(long z=t;z<r;z++)if(ends[sp_idx[z]]<ends[sp_idx[first]])first=z;
                unique_pair_keys[nu]=kk;
                ucnt[nu]=(int32_t)(r-t);ufe[nu]=ends[sp_idx[first]];nu++;t=r;
            }
            for(long t=0;t<nu;t++)if(ucnt[t]>=tau)m_new++;
            if(m_new==0)break;
            sp_nu=nu;
        }else{
            for(uint64_t u=0;u<count_space;u++)if(cnt[u]>=tau)m_new++;
            if(m_new==0)break;
        }
        if(L==cap){cap*=2;lv = static_cast<decltype(lv)>(realloc(lv,sizeof(Level)*cap));memset(lv+L,0,sizeof(Level)*(cap-L));}
        pl=&lv[L-1];
        Level *l=&lv[L];l->k=k+1;l->m=m_new;
        l->sup = static_cast<decltype(l->sup)>(xm(m_new*4));l->parent = static_cast<decltype(l->parent)>(xm(m_new*4));l->suffix = static_cast<decltype(l->suffix)>(xm(m_new*4));l->slot = static_cast<decltype(l->slot)>(xm(m_new*4));l->first_end = static_cast<decltype(l->first_end)>(xm(m_new*4));
        l->lt = static_cast<decltype(l->lt)>(xm(m_new*4));l->r1 = static_cast<decltype(l->r1)>(xm(m_new*4));l->D = static_cast<decltype(l->D)>(xm(m_new*4));l->eq = static_cast<decltype(l->eq)>(xm(m_new));l->ft = static_cast<decltype(l->ft)>(xm(m_new));
        l->ranks=allocate_ranks(m_new,k+1);
        int id=0;
        if(sparse){
            for(long t=0;t<sp_nu;t++){
                if(ucnt[t]<tau){ucnt[t]=0;continue;}
                uint64_t u=unique_pair_keys[t],pair=u/3;
                int32_t p=(int32_t)(pair/(uint64_t)m)+1,q=(int32_t)(pair%(uint64_t)m)+1;
                int C=(int)(u%3)-1;
                uint32_t slot=materialize_pattern(l,id,pl,p,q,C,strict);
                l->sup[id]=ucnt[t];l->parent[id]=p;l->suffix[id]=q;l->slot[id]=(int32_t)slot;l->first_end[id]=ufe[t];
                ucnt[t]=++id;
            }
            long g=0;
            for(long t=0;t<c;){
                long r=t;
                uint64_t kk=pair_keys[sp_idx[t]];while(r<c&&pair_keys[sp_idx[r]]==kk)r++;
                int32_t nid=ucnt[g++];for(long z=t;z<r;z++)nidv_[sp_idx[z]]=nid;t=r;
            }
            long na=0;
            for(long j=0;j<c;j++)if(nidv_[j]){ends[na]=ends[j];ids[na]=nidv_[j];na++;}
            free(pl->ranks);pl->ranks=NULL;
            a=na;m=m_new;k++;L++;
            if(L-2>=1)free_props(&lv[L-2]);
            continue;
        }
        for(uint64_t u=0;u<count_space;u++){
            if(cnt[u]>=tau){
                uint64_t pair=u/3;
                int32_t p=(int32_t)(pair/(uint64_t)m)+1,q=(int32_t)(pair%(uint64_t)m)+1;
                int C=(int)(u%3)-1;
                uint32_t slot=materialize_pattern(l,id,pl,p,q,C,strict);
                l->sup[id]=cnt[u];l->parent[id]=p;l->suffix[id]=q;l->slot[id]=(int32_t)slot;l->first_end[id]=fe[u];
                cnt[u]=++id;
            }else cnt[u]=0;
        }
        long na=0;
        for(long j=0;j<c;j++){
            int32_t nid=cnt[pair_keys[j]];
            if(nid){ends[na]=ends[j];ids[na]=nid;na++;}
        }
        free(pl->ranks);pl->ranks=NULL;
        a=na;m=m_new;k++;L++;
        if(L-2>=1)free_props(&lv[L-2]);
    }
    for(int i=0;i<L;i++){free(lv[i].ranks);lv[i].ranks=NULL;}
    free(pair_keys);free(unique_pair_keys);
    free(cnt);  free(fe);  free(ends); free(ids);
     free(nidv_); free(sp_idx); free(sp_tmp);  free(ucnt);  free(ufe);



    for(int i=0;i<L;i++) {
        for(int j=0;j<lv[i].m;j++)
            result.add(lv[i].first_end[j]-lv[i].k+1,lv[i].k,lv[i].sup[j]);
        free_props(&lv[i]);
        free(lv[i].sup); free(lv[i].parent); free(lv[i].suffix);
        free(lv[i].slot); free(lv[i].first_end);
        free(lv[i].ranks);
    }
    free(lv);
}
int main(int argc,char** argv) { return opp::run(argc,argv,"PEC-Pair",mine); }
