// One official OPST construction, repeated native maximal/closed queries on that tree.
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
#include "OPST.h"
#include <memory>
struct Query { int tau; double seconds; opp::Results frequent,closed,maximal; };
static bool valid(stNode*node,const OPST&tree){return node!=tree.root&&node->depth>=1&&node->start>=0&&node->depth<=tree.n-node->start;}
int main(int argc,char**argv){
    try{
        if(argc!=3&&argc!=5)throw std::runtime_error("INPUT T1,T2,... [--output-prefix PATH]");
        std::vector<int> thresholds;std::string s=argv[2],prefix;
        for(size_t start=0;start<s.size();){auto end=s.find(',',start);auto t=std::stoi(s.substr(start,end-start));if(t<2)throw std::runtime_error("official native OPST queries require tau >= 2");thresholds.push_back(t);if(end==std::string::npos)break;start=end+1;}
        if(thresholds.empty())throw std::runtime_error("empty threshold list");
        if(argc==5){if(std::string(argv[3])!="--output-prefix")throw std::runtime_error("bad option");prefix=argv[4];}
        double begin=opp::clock_s();auto x=opp::read(argv[1]);double loaded=opp::clock_s();
        std::unique_ptr<OPST> tree;
        if(!x.empty()){
            std::vector<int> input;
            {auto alphabet=x;std::sort(alphabet.begin(),alphabet.end());alphabet.erase(std::unique(alphabet.begin(),alphabet.end()),alphabet.end());input.reserve(x.size());for(auto v:x)input.push_back(int(std::lower_bound(alphabet.begin(),alphabet.end(),v)-alphabet.begin())+1);}
            int range=512;tree=std::make_unique<OPST>(input,range);
        }
        double constructed=opp::clock_s();std::vector<Query> answers;answers.reserve(thresholds.size());
        fprintf(stderr,"BUILD_DONE construct_s=%.6f\n",constructed-loaded);fflush(stderr);
        double query_total=0;
        for(int tau:thresholds){
            double q0=opp::clock_s();Query q;q.tau=tau;
            if(tree&&x.size()>=size_t(tau)){
                tree->MaxTauDFS(tau);
                // MaxTauDFS computes all leaf counts. Enumerate all frequent implicit depths
                // before native MaxFindNodes resets the native traversal state.
                {
                    std::vector<stNode*> stack{tree->root};
                    while(!stack.empty()){
                        auto node=stack.back();stack.pop_back();
                        if(node->leafCount<tau)continue;
                        if(node!=tree->root){
                            int first=std::max(1,node->parent->depth+1),last=std::min(node->depth,tree->n-node->start);
                            for(int k=first;k<=last;++k)q.frequent.add(node->start,k,node->leafCount);
                        }
                        for(auto& child:node->child)if(child.second->leafCount>=tau)stack.push_back(child.second);
                    }
                    std::unordered_map<stNode*,int> candidates;tree->MaxFindNodes(candidates);
                    for(auto& item:candidates)if(valid(item.first,*tree))q.maximal.add(item.first->start,item.first->depth,item.second);
                }
                {
                    tree->ClosedTauDFS(tau);
                    std::unordered_map<stNode*,int> candidates;tree->ClosedFindNodes(candidates);
                    for(auto& item:candidates)if(valid(item.first,*tree))q.closed.add(item.first->start,item.first->depth,item.second);
                }
            }
            answers.push_back(std::move(q));double q1=opp::clock_s();answers.back().seconds=q1-q0;query_total+=q1-q0;
            fprintf(stderr,"QUERY_DONE theta=%d query_s=%.6f\n",tau,q1-q0);fflush(stderr);
        }
        double peak=opp::peak_mib();
        // Capture all measurements before any optional result serialization.
        if(!prefix.empty())for(const auto&q:answers){
            auto base=prefix+"."+std::to_string(q.tau);
            opp::export_patterns(base+".freq.tsv",x,q.frequent);
            opp::export_patterns(base+".closed.tsv",x,q.closed);
            opp::export_patterns(base+".max.tsv",x,q.maximal);
        }
        printf("{\"algorithm\":\"OPST\",\"n\":%zu,\"construct_count\":%d,\"read_s\":%.9f,\"construct_s\":%.9f,\"queries_s\":%.9f,\"total_s\":%.9f,\"peak_memory_mib\":%.6f,\"queries\":[",x.size(),tree?1:0,loaded-begin,constructed-loaded,query_total,constructed-loaded+query_total,peak);
        for(size_t i=0;i<answers.size();++i){auto&q=answers[i];printf("%s{\"minsup\":%d,\"query_s\":%.9f,\"frequent\":%zu,\"closed\":%zu,\"maximal\":%zu,\"support_sum\":%llu}",i?",":"",q.tau,q.seconds,q.frequent.rows.size(),q.closed.rows.size(),q.maximal.rows.size(),(unsigned long long)q.frequent.support_sum);}
        printf("]}\n");fflush(stdout);
        return 0;
    }catch(const std::exception&e){fprintf(stderr,"%s\n",e.what());return 2;}
}
