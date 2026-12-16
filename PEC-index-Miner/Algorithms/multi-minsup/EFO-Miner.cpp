// EFO-Miner: LNode singly-linked lists with in-place node deletion (p->next = p->next->next),
// adapted to weak orders and standalone C++17 execution.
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
// Weak-order fusion: metadata construction only, not occurrence counting.
// Original permutation fusion has two outcomes in an endpoint gap; equality
// adds the third. Endpoints tied to an overlap group have a unique outcome.
namespace opp {
struct Pattern { Rank rank; std::vector<Pos> ends; };
struct Candidate { Rank rank; int rel; };
inline Rank prefix(const Rank& r) { return order(r.begin(), r.end()-1); }
inline Rank suffix(const Rank& r) { return order(r.begin()+1, r.end()); }
inline int endpoint_key(const Rank& r, size_t at, size_t begin, size_t end) {
    Rank mid(r.begin()+begin, r.begin()+end);
    std::sort(mid.begin(), mid.end());
    mid.erase(std::unique(mid.begin(), mid.end()), mid.end());
    auto p = std::lower_bound(mid.begin(), mid.end(), r[at]);
    int smaller = int(p-mid.begin());
    return p != mid.end() && *p == r[at] ? 4*(smaller+1) : 4*smaller+2;
}
inline std::vector<Candidate> fuse(const Rank& p, const Rank& q) {
    Rank middle = suffix(p);
    if (middle != prefix(q)) return {};
    size_t k = p.size();
    Rank keys(k+1);
    for (size_t i=1; i<k; ++i) keys[i] = 4*middle[i-1];
    keys[0] = endpoint_key(p, 0, 1, k);
    keys[k] = endpoint_key(q, k-1, 0, k-1);
    if (keys[0] != keys[k] || keys[0] % 4 == 0)
        return {{order(keys.begin(), keys.end()), relation(keys[0], keys[k])}};
    std::vector<Candidate> out;
    for (int rel : {-1, 0, 1}) {
        auto v = keys; v[0] += rel;
        out.push_back({order(v.begin(), v.end()), rel});
    }
    return out;
}
inline std::vector<Pattern> seeds(const std::vector<double>& x, int tau, Results& result) {
    std::array<std::vector<Pos>,3> ends;
    for (size_t i=1; i<x.size(); ++i) ends[relation(x[i-1],x[i])+1].push_back(Pos(i));
    std::vector<Pattern> level;
    for (int rel=-1; rel<=1; ++rel) if (ends[rel+1].size() >= size_t(tau)) {
        Rank r = rel < 0 ? Rank{1,2} : rel > 0 ? Rank{2,1} : Rank{1,1};
        result.add(ends[rel+1][0]-1, 2, ends[rel+1].size());
        level.push_back({std::move(r), std::move(ends[rel+1])});
    }
    return level;
}
inline void retain(const std::vector<Candidate>& candidates, std::array<std::vector<Pos>,3>& matches,
                   int tau, Results& result, std::vector<Pattern>& next) {
    for (const auto& c : candidates) {
        auto& pos = matches[c.rel+1];
        if (pos.size() >= size_t(tau)) {
            result.add(pos.front()+1-c.rank.size(), c.rank.size(), pos.size());
            next.push_back({c.rank, std::move(pos)});
        }
    }
}
// Linked occurrence lists for OPF and OUTO, matching their destructive join.
struct Chain {
    static constexpr Pos nil = UINT32_MAX;
    struct Node { Pos end, next; };
    std::vector<Node> nodes;
    Pos head = nil;
    size_t remaining = 0;
    explicit Chain(const std::vector<Pos>& ends) : remaining(ends.size()) {
        nodes.reserve(ends.size());
        for (size_t i=0; i<ends.size(); ++i)
            nodes.push_back({ends[i], i+1<ends.size() ? Pos(i+1) : nil});
        if (!ends.empty()) head = 0;
    }
};
inline std::array<std::vector<Pos>,3> linked_join(Chain& p, Chain& q,
                                               const std::vector<double>& x, size_t k) {
    std::array<std::vector<Pos>,3> out;
    Pos* a = &p.head; Pos* b = &q.head;
    size_t used=0;
    while (*a != Chain::nil && *b != Chain::nil) {
        auto& pn = p.nodes[*a]; auto& qn = q.nodes[*b];
        if (qn.end == pn.end+1) {
            out[relation(x[qn.end-k],x[qn.end])+1].push_back(qn.end);
            *a = pn.next; *b = qn.next; ++used;
        } else if (pn.end+1 < qn.end) a = &pn.next;
        else b = &qn.next;
    }
    p.remaining -= used; q.remaining -= used;
    return out;
}
}

struct LNode {
    opp::Pos data;
    LNode* next;
};

static LNode* build_list(const std::vector<opp::Pos>& ends) {
    LNode* head = new LNode{opp::Pos(ends.size()), nullptr};
    LNode* tail = head;
    for (opp::Pos v : ends) {
        LNode* node = new LNode{v, nullptr};
        tail->next = node;
        tail = node;
    }
    return head;
}

static void free_list(LNode* head) {
    while (head != nullptr) {
        LNode* nxt = head->next;
        delete head;
        head = nxt;
    }
}

static void mine(const std::vector<double>& x, int tau, opp::Results& result) {
    using namespace opp;
    auto level = seeds(x, tau, result);
    while (!level.empty()) {
        std::vector<Pattern> next;
        std::vector<LNode*> Lb;
        Lb.reserve(level.size());
        for (const auto& p : level) Lb.push_back(build_list(p.ends));
        for (size_t i = 0; i < level.size(); ++i) {
            const auto& pat_i = level[i];
            LNode* L = build_list(pat_i.ends);
            size_t k = pat_i.rank.size();
            for (size_t j = 0; j < level.size(); ++j) {
                if (L->data < size_t(tau)) break;
                if (Lb[j]->data < size_t(tau)) continue;
                const auto& pat_j = level[j];
                auto candidates = fuse(pat_i.rank, pat_j.rank);
                if (candidates.empty()) continue;
                std::array<std::vector<Pos>, 3> matches;
                LNode* p = L;
                LNode* q = Lb[j];
                size_t used = 0;
                while (p->next != nullptr && q->next != nullptr) {
                    if (q->next->data == p->next->data + 1) {
                        Pos end = q->next->data;
                        matches[relation(x[end - k], x[end]) + 1].push_back(end);
                        LNode* dp = p->next; p->next = dp->next; delete dp;
                        LNode* dq = q->next; q->next = dq->next; delete dq;
                        ++used;
                    } else if (p->next->data + 1 < q->next->data) {
                        p = p->next;
                    } else {
                        q = q->next;
                    }
                }
                L->data -= Pos(used);
                Lb[j]->data -= Pos(used);
                retain(candidates, matches, tau, result, next);
            }
            free_list(L);
        }
        for (LNode* head : Lb) free_list(head);
        level = std::move(next);
    }
}
struct Filtered { opp::Results closed, maximal; };
inline Filtered filter_patterns(const std::vector<double>& x,const opp::Results& frequent,int tau) {
    struct Info { size_t id; uint32_t extension=0; };
    std::unordered_map<opp::Rank,Info,opp::RankHash> patterns;
    patterns.reserve(frequent.rows.size()*2+1);
    for(size_t i=0;i<frequent.rows.size();++i){
        auto row=frequent.rows[i];
        auto rank=opp::order(x.begin()+row.start,x.begin()+row.start+row.length);
        if(!patterns.emplace(std::move(rank),Info{i,0}).second) throw std::runtime_error("duplicate frequent pattern");
    }
    for(const auto& entry:patterns){
        const auto& p=entry.first;
        if(p.size()<2) continue;
        auto support=frequent.rows[entry.second.id].support;
        auto prefix=opp::order(p.begin(),p.end()-1),suffix=opp::order(p.begin()+1,p.end());
        for(const auto* key:{&prefix,&suffix}){
            auto it=patterns.find(*key);
            if(it==patterns.end()) throw std::runtime_error("frequent subpattern missing");
            it->second.extension=std::max(it->second.extension,support);
        }
    }
    Filtered answer;
    for(const auto& entry:patterns){
        auto row=frequent.rows[entry.second.id];auto ext=entry.second.extension;
        if(ext<row.support) answer.closed.add(row.start,row.length,row.support);
        if(ext<uint32_t(tau)) answer.maximal.add(row.start,row.length,row.support);
    }
    return answer;
}

int main(int argc,char**argv){
    try{
        if(argc!=3&&argc!=5) throw std::runtime_error("INPUT TAU [--output-prefix PATH]");
        int tau=std::stoi(argv[2]);if(tau<1)throw std::runtime_error("tau must be positive");
        std::string prefix;
        if(argc==5){if(std::string(argv[3])!="--output-prefix")throw std::runtime_error("bad option");prefix=argv[4];}
        double begin=opp::clock_s();auto x=opp::read(argv[1]);double loaded=opp::clock_s();
        opp::Results frequent;
        if(x.size()>=size_t(tau)){frequent.add(0,1,x.size());mine(x,tau,frequent);}
        double mined=opp::clock_s();
        auto selected=filter_patterns(x,frequent,tau);
        double filtered=opp::clock_s();double peak=opp::peak_mib();
        if(!prefix.empty()){
            opp::export_patterns(prefix+".freq.tsv",x,frequent);
            opp::export_patterns(prefix+".closed.tsv",x,selected.closed);
            opp::export_patterns(prefix+".max.tsv",x,selected.maximal);
        }
        printf("{\"algorithm\":\"%s\",\"n\":%zu,\"minsup\":%d,\"mining_count\":1,\"read_s\":%.9f,\"mining_s\":%.9f,\"filter_s\":%.9f,\"total_s\":%.9f,\"peak_memory_mib\":%.6f,\"frequent\":%zu,\"closed\":%zu,\"maximal\":%zu,\"support_sum\":%llu}\n","EFO-Miner",x.size(),tau,loaded-begin,mined-loaded,filtered-mined,filtered-loaded,peak,frequent.rows.size(),selected.closed.rows.size(),selected.maximal.rows.size(),(unsigned long long)frequent.support_sum);
        return 0;
    }catch(const std::exception&e){fprintf(stderr,"%s\n",e.what());return 2;}
}

