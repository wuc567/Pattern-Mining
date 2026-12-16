// Official OPST construction plus all frequent explicit AND implicit loci.
// Supports weak orders natively. Tree construction and coordinate compression
// are timed; no maximal/closed filtering or query index is executed.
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
static void mine(const std::vector<double>& x,int tau,opp::Results& result) {
    std::vector<int> input;
    {
        std::vector<double> alphabet=x;
        std::sort(alphabet.begin(),alphabet.end());
        alphabet.erase(std::unique(alphabet.begin(),alphabet.end()),alphabet.end());
        input.reserve(x.size());
        for (double v : x) input.push_back(int(std::lower_bound(alphabet.begin(),alphabet.end(),v)-alphabet.begin())+1);
    }
    int range=512;
    OPST tree(input,range);
    std::vector<std::pair<stNode*,bool>> stack{{tree.root,false}};
    while (!stack.empty()) {
        auto [node,visited]=stack.back(); stack.pop_back();
        if (!visited) {
            stack.push_back({node,true});
            for (const auto& child : node->child) stack.push_back({child.second,false});
        } else {
            int count=node->child.empty() ? 1 : 0;
            for (const auto& child : node->child) count+=child.second->leafCount;
            node->leafCount=count;
            if (node==tree.root || count<tau) continue;
            int first=std::max(2,node->parent->depth+1);
            int last=std::min(node->depth,tree.n-node->start); // Exclude terminator.
            for (int length=first;length<=last;++length)
                result.add(node->start,length,count);
        }
    }
}
int main(int argc,char** argv) { return opp::run(argc,argv,"OPST",mine); }
