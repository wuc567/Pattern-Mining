## PEC-Index Miner: Efficient Order-Preserving Pattern Mining with Multi-Threshold Queries

Yajie Zhang, Youxi Wu, Yueming Ren, and Yan Li

***

#### Abstract:
Order-preserving pattern (OPP) mining is a se- quential pattern mining method for discovering frequent trends in time series. In many applications, time series need to be mined under multiple support thresholds, whereas existing OPP mining methods use a fixed threshold, resulting in repeated mining. Moreover, their mining efficiency remains limited, es- pecially on large-scale datasets. To efficiently mine frequent OPPs under multiple support thresholds, this paper presents an algorithm called PEC-Index Miner, which consists of a pattern extension counting (PEC) algorithm and index construction to support multi-threshold queries for frequent, closed frequent, and maximal frequent OPPs. For pattern mining, PEC algorithm represents each sub-pattern pair by a compact extension key instead of the redundant pattern ID pair, and calculates support in a single pass over an array of pattern IDs, rather than iterating over pattern pairs separately for occurrence matching. Then PEC directly generates super-patterns from frequent extension keys, avoiding performing pattern fusion. For index construc- tion, PEC-Index records the support and maximum extension support of each frequent pattern to support multi-threshold queries for frequent, closed, and maximal OPPs without repeated mining. Experiments on six datasets ranging from 420,551 to 300 million data points with six competitive algorithms show that PEC is 6.09 to 22.57 times faster than state-of-the-art mining algorithms, and PEC-Index Miner is 30.57 to 57.69 times faster under multi-threshold queries.

---

#### Datasets:
[Dataset](./Datasets)

#### Algorithms:

[PEC and all competitive algorithms](./Algorithms/mining-only)

[PEC-Index Miner and all competitive algorithms](./Algorithms/multi-minsup)
