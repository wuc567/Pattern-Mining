// PEC-Pair: prefix-suffix-relation counting and pattern fusion.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>

static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec+t.tv_nsec*1e-9; }
static void *xm(size_t b){ void *p = malloc(b?b:1); if(!p){fprintf(stderr,"oom\n");exit(3);} return p; }
static void *xc(size_t n,size_t s){ void *p = calloc(n?n:1,s); if(!p){fprintf(stderr,"oom\n");exit(3);} return p; }

typedef struct {
    int k; int32_t m;
    int32_t *sup, *parent, *suffix, *slot, *first_end;
    int32_t *lt, *r1, *D; uint8_t *eq, *ft;
    int32_t *ranks;
} Level;

static double *read_input(const char *fn, long *n){
    size_t L=strlen(fn);
    FILE *f=fopen(fn,"rb"); if(!f){ perror(fn); exit(1); }
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    if(L>4 && !strcmp(fn+L-4,".f64")){
        *n=sz/8; double *x = static_cast<decltype(x)>(xm(*n*8)); if(fread(x,8,*n,f)!=(size_t)*n){fprintf(stderr,"read\n");exit(2);} fclose(f); return x;
    }
    char *buf = static_cast<decltype(buf)>(xm(sz+1)); if(fread(buf,1,sz,f)!=(size_t)sz){fprintf(stderr,"read\n");exit(2);} buf[sz]=0; fclose(f);
    long cap=1<<20, c=0; double *x = static_cast<decltype(x)>(xm(cap*8)); char *p=buf, *e;
    while(1){ while(*p && !( (*p>='0'&&*p<='9') || *p=='-' || *p=='+' || *p=='.')) p++; if(!*p) break;
              double v=strtod(p,&e); if(e==p){ p++; continue; } if(c==cap){ cap*=2; x = static_cast<decltype(x)>(realloc(x,cap*8));} x[c++]=v; p=e; }
    free(buf); *n=c; return x;
}

typedef struct { uint64_t *k; int32_t *v; uint64_t mask; } HT;
static inline uint64_t mix(uint64_t z){ z+=0x9e3779b97f4a7c15ULL; z=(z^(z>>30))*0xbf58476d1ce4e5b9ULL; z=(z^(z>>27))*0x94d049bb133111ebULL; return z^(z>>31); }
static void ht_init(HT *h, long n){ uint64_t c=16; while(c<(uint64_t)n*2) c<<=1; h->k = static_cast<decltype(h->k)>(xm(8*c)); h->v = static_cast<decltype(h->v)>(xm(4*c)); memset(h->k,0xff,8*c); h->mask=c-1; }
static void ht_put(HT *h, uint64_t key, int32_t v){ uint64_t i=mix(key)&h->mask; while(h->k[i]!=UINT64_MAX) i=(i+1)&h->mask; h->k[i]=key; h->v[i]=v; }
static int32_t ht_get(HT *h, uint64_t key){ uint64_t i=mix(key)&h->mask; while(h->k[i]!=UINT64_MAX){ if(h->k[i]==key) return h->v[i]; i=(i+1)&h->mask; } return 0; }

static void free_props(Level *l){ free(l->lt); free(l->r1); free(l->D); free(l->eq); free(l->ft); l->lt=l->r1=l->D=NULL; l->eq=l->ft=NULL; }

static void radix_idx(const uint32_t *key, long nn, int32_t *idx, int32_t *tmp){
    static long cb[65536];
    for(long i=0;i<nn;i++) idx[i]=(int32_t)i;
    for(int pass=0;pass<2;pass++){ int sh=pass*16; memset(cb,0,sizeof(cb));
        for(long i=0;i<nn;i++) cb[(key[idx[i]]>>sh)&0xffff]++;
        long s=0; for(int b=0;b<65536;b++){ long t=cb[b]; cb[b]=s; s+=t; }
        for(long i=0;i<nn;i++){ int32_t v=idx[i]; tmp[cb[(key[v]>>sh)&0xffff]++]=v; }
        memcpy(idx,tmp,sizeof(int32_t)*nn); }
}
static long *g_off; static int g_L;
static inline void locate(long v, int *lev, int *j){ int a=0,b=g_L; while(b-a>1){ int md=(a+b)/2; if(g_off[md]<=v) a=md; else b=md; } *lev=a; *j=(int)(v-g_off[a]); }

static int32_t *nidv_, *sp_idx, *sp_tmp, *ufe, *ucnt; static long sp_nu;

static double med5(double *a){ for(int i=1;i<5;i++){ double v=a[i]; int j=i-1; while(j>=0 && a[j]>v){ a[j+1]=a[j]; j--; } a[j+1]=v; } return a[2]; }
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

int main(int argc, char **argv){
    if(argc<3){ fprintf(stderr,"usage: %s input tau0 [-sem op|strict] [-q t1,t2] [-topk K] [-count N] [-dump-max T F] [-dump-closed T F] [-dump-freq T F]\n",argv[0]); return 1; }
    const char *fn=argv[1]; int tau=atoi(argv[2]); int strict=0; char *qs=NULL; long topk=0, ncount=0;
    int dmax_t=-1, dcl_t=-1, dfr_t=-1, contracts=0; const char *ddir=NULL; const char *dmax_f=NULL,*dcl_f=NULL,*dfr_f=NULL;
    for(int i=3;i<argc;i++){
        if(!strcmp(argv[i],"-sem")&&i+1<argc){ strict=!strcmp(argv[++i],"strict"); }
        else if(!strcmp(argv[i],"-q")&&i+1<argc) qs=argv[++i];
        else if(!strcmp(argv[i],"-topk")&&i+1<argc) topk=atol(argv[++i]);
        else if(!strcmp(argv[i],"-count")&&i+1<argc) ncount=atol(argv[++i]);
        else if(!strcmp(argv[i],"-contracts")) contracts=1;
        else if(!strcmp(argv[i],"-dump-dir")&&i+1<argc) ddir=argv[++i];
        else if(!strcmp(argv[i],"-dump-max")&&i+2<argc){ dmax_t=atoi(argv[++i]); dmax_f=argv[++i]; }
        else if(!strcmp(argv[i],"-dump-closed")&&i+2<argc){ dcl_t=atoi(argv[++i]); dcl_f=argv[++i]; }
        else if(!strcmp(argv[i],"-dump-freq")&&i+2<argc){ dfr_t=atoi(argv[++i]); dfr_f=argv[++i]; }
    }
    double tr0=now(); long n; double *x=read_input(fn,&n); double tr1=now();
    double t0=now();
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
        if(space>UINT32_MAX-1){fprintf(stderr,"key space overflow\n");return 4;}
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
    double t1=now();

    // Closed/maximal annotations.
    long P=0; int32_t maxsup2=0; long *off = static_cast<decltype(off)>(xm(sizeof(long)*(L+1))); off[0]=0;
    for(int i=0;i<L;i++) off[i+1]=off[i]+lv[i].m;
    P=off[L]; g_off=off; g_L=L;
    if(L) for(int j=0;j<lv[0].m;j++) if(lv[0].sup[j]>maxsup2) maxsup2=lv[0].sup[j];
    int32_t *fext = static_cast<decltype(fext)>(xc(P,4));
    for(int i=1;i<L;i++){ Level *chl=&lv[i];
        for(int j=0;j<chl->m;j++){ int s=chl->sup[j]; long pp=off[i-1]+chl->parent[j]-1, qq=off[i-1]+chl->suffix[j]-1;
            if(fext[pp]<s) fext[pp]=s; if(fext[qq]<s) fext[qq]=s; } }
    for(int i=0;i<L;i++){ free(lv[i].suffix); lv[i].suffix=NULL; if(!ncount){ free(lv[i].parent); free(lv[i].slot); lv[i].parent=lv[i].slot=NULL; } }
    double t2=now();

    // Support index.
    uint32_t *rk = static_cast<decltype(rk)>(xm(P*4)); int32_t *ord = static_cast<decltype(ord)>(xm(P*4)), *tmpi = static_cast<decltype(tmpi)>(xm(P*4));
    { long v=0; for(int i=0;i<L;i++) for(int j=0;j<lv[i].m;j++,v++) rk[v]=UINT32_MAX-(uint32_t)lv[i].sup[j]; }
    radix_idx(rk,P,ord,tmpi); free(rk); free(tmpi);
    int32_t *ssup = static_cast<decltype(ssup)>(xm(P*4)), *sext = static_cast<decltype(sext)>(xm(P*4));
    for(long i=0;i<P;i++){ int lev,j; locate(ord[i],&lev,&j); ssup[i]=lv[lev].sup[j]; sext[i]=fext[ord[i]]; }
    free(fext);
    long NC=0; for(long i=0;i<P;i++) if(sext[i]<ssup[i]) NC++;
    int32_t *cid = static_cast<decltype(cid)>(xm(NC*4)); { long t=0; for(long i=0;i<P;i++) if(sext[i]<ssup[i]) cid[t++]=(int32_t)i; }
    long NB1=(P+31)/32, NB2=(P+1023)/1024; int32_t *m1 = static_cast<decltype(m1)>(xm(NB1*4)), *m2 = static_cast<decltype(m2)>(xm(NB2*4));
    for(long b=0;b<NB1;b++){ int32_t mn=INT32_MAX; for(long i=b*32;i<P&&i<b*32+32;i++) if(sext[i]<mn) mn=sext[i]; m1[b]=mn; }
    for(long b=0;b<NB2;b++){ int32_t mn=INT32_MAX; for(long i=b*32;i<NB1&&i<b*32+32;i++) if(m1[i]<mn) mn=m1[i]; m2[b]=mn; }
    HT *ch = static_cast<decltype(ch)>(xc(L,sizeof(HT))); double hbytes=0;
    if(ncount) for(int i=1;i<L;i++){ ht_init(&ch[i],lv[i].m); hbytes+=(double)(ch[i].mask+1)*12; for(int j=0;j<lv[i].m;j++) ht_put(&ch[i],((uint64_t)lv[i].parent[j]<<20)|(uint64_t)lv[i].slot[j],j+1); }
    double t3=now();
    double ibytes = (double)P*(4+4)
                  + (ncount? (double)P*8 : 0)
                  + (double)P*12 + (double)NC*4 + (double)(NB1+NB2)*4 + hbytes + (double)(L+1)*8;
    long closed_all=NC+(n>=tau);
    printf("BUILD n=%ld tau0=%d sem=%s levels=%d maxlen=%d patterns=%ld closed=%ld read_s=%.9f build_s=%.9f annotate_s=%.9f index_s=%.9f work=%lld index_MB=%.1f bytes_per_pattern=%.1f\n",
           n,tau,strict?"strict":"op",L,L?lv[L-1].k:1,P,closed_all,tr1-tr0,t1-t0,t2-t1,t3-t2,(long long)total_work,ibytes/1048576,P?ibytes/P:0);

    double multi_query_s=0; int multi_query_count=0;
    // Threshold queries.
    int nq=0; int qv[256]; if(qs){ char *tmp=strdup(qs); for(char *tok=strtok(tmp,",");tok&&nq<256;tok=strtok(NULL,",")) qv[nq++]=atoi(tok); free(tmp);} else qv[nq++]=tau;
    int32_t *outbuf = static_cast<decltype(outbuf)>(xm((P?P:1)*4));
    for(int qi=0;qi<nq;qi++){
        int th=qv[qi]; if(th<tau){ printf("QUERY theta=%d skipped (< tau0)\n",th); continue; }
        double q0=now();
        long lo=0,hi=P; while(lo<hi){ long md=(lo+hi)/2; if(ssup[md]>=th) lo=md+1; else hi=md; } long nf=lo;
        double q1=now();
        long a2=0,b2=NC; while(a2<b2){ long md=(a2+b2)/2; if(ssup[cid[md]]>=th) a2=md+1; else b2=md; } long ncl=a2+(n>=th);
        double q2=now();
        long nm=0;
        for(long b2=0;b2*1024<nf;b2++){ if(m2[b2]>=th) continue;
            for(long b1=b2*32;b1<b2*32+32 && b1*32<nf;b1++){ if(m1[b1]>=th) continue;
                for(long i=b1*32;i<b1*32+32 && i<nf;i++) if(sext[i]<th) outbuf[nm++]=(int32_t)i; } }
        int len1max = (n>=th && maxsup2<th) ? 1 : 0;
        double q3=now(); multi_query_s+=q3-q0; multi_query_count++;
        printf("QUERY theta=%d frequent=%ld closed=%ld maximal=%ld t_freq_s=%.12f t_closed_s=%.12f t_max_s=%.12f\n",th,nf+(n>=th),ncl,nm+len1max,q1-q0,q2-q1,q3-q2);


    }

    { struct rusage usage; getrusage(RUSAGE_SELF,&usage); printf("MULTI_SUMMARY construct_count=1 query_count=%d construct_s=%.12f queries_s=%.12f total_s=%.12f peak_memory_mib=%.6f\n",multi_query_count,t3-t0,multi_query_s,t3-t0+multi_query_s,(double)usage.ru_maxrss/1024.0); }
    // Deferred export: outside all measured construction/query intervals.
    for(int qi=0;qi<nq;qi++){
        int th=qv[qi]; if(th<tau) continue;
        long nf=0; while(nf<P && ssup[nf]>=th) nf++;
        long ncl=0; while(ncl<NC && ssup[cid[ncl]]>=th) ncl++; ncl+=(n>=th);
        long nm=0;
        for(long i=0;i<nf;i++) if(sext[i]<th) outbuf[nm++]=(int32_t)i;
        int len1max=(n>=th && maxsup2<th);
        const char *df[3]={dmax_f,dcl_f,dfr_f}; int dt[3]={dmax_t,dcl_t,dfr_t};
        char dbuf[2][4096];
        if(ddir){ snprintf(dbuf[0],4096,"%s/max_%d.txt",ddir,th); snprintf(dbuf[1],4096,"%s/closed_%d.txt",ddir,th); df[0]=dbuf[0]; df[1]=dbuf[1]; dt[0]=dt[1]=th; }
        for(int w=0;w<3;w++) if(df[w] && dt[w]==th){
            FILE *o=fopen(df[w],"w"); if(!o){ fprintf(stderr,"cannot write %s\n",df[w]); exit(5); }
            #define PUTV(i) do{ int lev_,j_; locate(ord[i],&lev_,&j_); Level *l_=&lv[lev_]; fprintf(o,"%d %d %d\n",l_->first_end[j_]-l_->k+1,l_->k,l_->sup[j_]); }while(0)
            if(w==0){ for(long i=0;i<nm;i++) PUTV(outbuf[i]); if(len1max) fprintf(o,"0 1 %ld\n",n); }
            if(w==1){ for(long t=0;t<ncl-(n>=th);t++) PUTV(cid[t]); if(n>=th) fprintf(o,"0 1 %ld\n",n); }
            if(w==2){ for(long i=0;i<nf;i++) PUTV(i); if(n>=th) fprintf(o,"0 1 %ld\n",n); }
            fclose(o);
        }
    }
    // Output contract timings.
    if(contracts){
        int32_t *bid = static_cast<decltype(bid)>(xm((P+1)*4)), *bsup = static_cast<decltype(bsup)>(xm((P+1)*4)), *cst = static_cast<decltype(cst)>(xm((P+1)*4)), *cln = static_cast<decltype(cln)>(xm((P+1)*4)), *csp = static_cast<decltype(csp)>(xm((P+1)*4));
        int32_t *mst = static_cast<decltype(mst)>(xm((P+1)*4)), *mln = static_cast<decltype(mln)>(xm((P+1)*4)), *msp = static_cast<decltype(msp)>(xm((P+1)*4));
        for(int qi=0;qi<nq;qi++){
            int th=qv[qi]; if(th<tau) continue;
            double TA[5],TBc[5],TBm[5],TCc[5],TCm[5]; long nf=0,ncl=0,nm=0,nbc=0,nbm=0,ncc=0,ncm=0;
            long long cs_sup=0,cs_len=0,ms_sup=0,ms_len=0;
            int len1 = n>=th, len1max = (n>=th && maxsup2<th);
            for(int rep=0;rep<5;rep++){
                double a0=now();
                { long lo=0,hi=P; while(lo<hi){ long md=(lo+hi)/2; if(ssup[md]>=th) lo=md+1; else hi=md; } nf=lo; }
                { long a2=0,b2=NC; while(a2<b2){ long md=(a2+b2)/2; if(ssup[cid[md]]>=th) a2=md+1; else b2=md; } ncl=a2; }
                nm=0;
                for(long q2=0;q2*1024<nf;q2++){ if(m2[q2]>=th) continue;
                    for(long q1=q2*32;q1<q2*32+32 && q1*32<nf;q1++){ if(m1[q1]>=th) continue;
                        for(long i=q1*32;i<q1*32+32 && i<nf;i++) nm += sext[i]<th; } }
                double a1=now(); TA[rep]=a1-a0;

                a0=now(); nbc=0; for(long t=0;t<ncl;t++){ bid[nbc]=cid[t]; bsup[nbc]=ssup[cid[t]]; nbc++; }
                if(len1){ bid[nbc]=-1; bsup[nbc]=(int32_t)n; nbc++; } a1=now(); TBc[rep]=a1-a0;

                a0=now(); nbm=0;
                for(long q2=0;q2*1024<nf;q2++){ if(m2[q2]>=th) continue;
                    for(long q1=q2*32;q1<q2*32+32 && q1*32<nf;q1++){ if(m1[q1]>=th) continue;
                        for(long i=q1*32;i<q1*32+32 && i<nf;i++) if(sext[i]<th){ bid[nbm]=(int32_t)i; bsup[nbm]=ssup[i]; nbm++; } } }
                if(len1max){ bid[nbm]=-1; bsup[nbm]=(int32_t)n; nbm++; } a1=now(); TBm[rep]=a1-a0;

                a0=now(); ncc=0;
                for(long t=0;t<ncl;t++){ int lev,j; locate(ord[cid[t]],&lev,&j); Level *l=&lv[lev];
                    cst[ncc]=l->first_end[j]-l->k+1; cln[ncc]=l->k; csp[ncc]=l->sup[j]; ncc++; }
                if(len1){ cst[ncc]=0; cln[ncc]=1; csp[ncc]=(int32_t)n; ncc++; } a1=now(); TCc[rep]=a1-a0;

                a0=now(); ncm=0;
                for(long q2=0;q2*1024<nf;q2++){ if(m2[q2]>=th) continue;
                    for(long q1=q2*32;q1<q2*32+32 && q1*32<nf;q1++){ if(m1[q1]>=th) continue;
                        for(long i=q1*32;i<q1*32+32 && i<nf;i++) if(sext[i]<th){ int lev,j; locate(ord[i],&lev,&j); Level *l=&lv[lev];
                            mst[ncm]=l->first_end[j]-l->k+1; mln[ncm]=l->k; msp[ncm]=l->sup[j]; ncm++; } } }
                if(len1max){ mst[ncm]=0; mln[ncm]=1; msp[ncm]=(int32_t)n; ncm++; } a1=now(); TCm[rep]=a1-a0;
            }
            double tA=med5(TA), tBc=med5(TBc), tBm=med5(TBm), tCc=med5(TCc), tCm=med5(TCm);

            for(long t=0;t<ncc;t++){ cs_sup+=csp[t]; cs_len+=cln[t]; }
            for(long t=0;t<ncm;t++){ ms_sup+=msp[t]; ms_len+=mln[t]; }
            printf("PPC theta=%d tA_s=%.12f tB_closed_s=%.12f tB_max_s=%.12f tC_closed_s=%.12f tC_max_s=%.12f frequent=%ld closed=%ld maximal=%ld max_sumsup=%lld max_sumlen=%lld closed_sumsup=%lld closed_sumlen=%lld\n",
                   th,tA,tBc,tBm,tCc,tCm,nf+len1,ncl+len1,nm+len1max,ms_sup,ms_len,cs_sup,cs_len);
        }
    }
    if(topk>0){ double q0=now(); long kk=topk<P?topk:P; long long s=0; for(long i=0;i<kk;i++) s+=ssup[i]; double q1=now();
        printf("TOPK k=%ld t_s=%.12f (checksum %lld)\n",kk,q1-q0,s); }
    if(ncount>0 && L>0){

        srand(12345); int maxk=lv[L-1].k; double tq=0; long hits=0, checked=0, bad=0;
        int32_t *pat = static_cast<decltype(pat)>(xm(4*(maxk+1))); uint8_t *firstv = static_cast<decltype(firstv)>(xm(maxk+1));
        for(long it=0;it<ncount;it++){
            int kmax=maxk<64?maxk:64; int kk=2+rand()%(kmax-1); long s=((long)rand()*RAND_MAX+rand())%(n-kk);

            for(int i=0;i<kk;i++){ int r=1; for(int j=0;j<kk;j++){ if(x[s+j]<x[s+i]){ int dup=0; for(int t=0;t<j;t++) if(x[s+t]==x[s+j]) {dup=1;break;} if(!dup) r++; } } pat[i]=r; }
            double q0=now();

            int32_t cur=0; int ok=1;
            { int kind = pat[1]>pat[0]?0:(pat[1]<pat[0]?1:2); int want_lt = kind==0?1:0, want_eq = kind==2;
              cur=0; for(int j=0;j<lv[0].m;j++) if(lv[0].lt[j]==want_lt && lv[0].eq[j]==want_eq){ cur=j+1; break; }
              if(!cur) ok=0; }

            for(int j=0;j<kk;j++){ firstv[j]=1; for(int t=0;t<j;t++) if(pat[t]==pat[j]){ firstv[j]=0; break; } }
            for(int i=2;i<kk && ok;i++){
                int lt=0, eq=0;
                for(int j=0;j<i;j++){ if(pat[j]==pat[i]) eq=1; else if(pat[j]<pat[i] && firstv[j]) lt++; }
                if(strict && eq){ ok=0; break; }
                uint32_t slot = strict ? (uint32_t)lt : (uint32_t)(2*lt+eq);
                int32_t nx=ht_get(&ch[i-1],((uint64_t)cur<<20)|slot); if(!nx){ ok=0; break; } cur=nx;
            }
            int32_t sup = ok ? lv[kk-2].sup[cur-1] : 0;
            tq+=now()-q0; if(sup) hits++;
            if(checked<200 && ok && (double)n*kk*kk<=4e8){
                long bf=0;
                for(long t=0;t+kk<=n;t++){
                    int same=1;
                    for(int i=0;i<kk&&same;i++){
                        for(int j=i+1;j<kk&&same;j++){
                            int a1=(x[t+i]<x[t+j])?-1:(x[t+i]>x[t+j]?1:0);
                            int b1=(pat[i]<pat[j])?-1:(pat[i]>pat[j]?1:0);
                            if(a1!=b1) same=0;
                        }
                    }
                    bf+=same;
                }
                if(bf!=sup) bad++; checked++; }
        }
        printf("COUNT queries=%ld found=%ld avg_us=%.3f verified=%ld mismatches=%ld\n",ncount,hits,tq/ncount*1e6,checked,bad);
    }
    return 0;
}
