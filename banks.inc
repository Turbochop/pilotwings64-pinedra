enum { SEQ=0x618b70, BANK=0x62d460, TABLE=0x6314d0, FXBANK=0x4b579c, FXTABLE=0x4bbf8c };
typedef struct {const uint8_t *wave;int count,begin,end;int16_t *pcm;} Sample;
typedef struct {float l,r;} Stereo;
static Sample samples[192];
static int nsamples;
static int clip16(int x){return x<-32768?-32768:x>32767?32767:x;}
static Sample *decode_sample(int fx,const uint8_t *sound){
    const uint8_t *bank=rom+(fx?FXBANK:BANK),*table=rom+(fx?FXTABLE:TABLE);
    const uint8_t *wave=bank+u32(sound+8);
    for(int i=0;i<nsamples;i++)if(samples[i].wave==wave)return samples+i;
    check(nsamples<192 && wave[8]==0,"expected ADPCM wave");
    Sample *s=&samples[nsamples++];
    s->wave=wave;
    const uint8_t *book=bank+u32(wave+16),*src=table+u32(wave);
    check(u32(book)==2 && u32(book+4)<=16 && src+u32(wave+4)<=rom+ROM_SIZE,"sample book");
    s->count=u32(wave+4)/9*16;
    s->pcm=calloc(s->count+1,sizeof(int16_t));
    check(s->pcm!=NULL,"sample allocation");
    if(u32(wave+12)){
        const uint8_t *loop=bank+u32(wave+12);
        s->begin=u32(loop);s->end=u32(loop+4);
        check(s->begin<s->end && s->end<=s->count,"wave loop bounds");
    }
    int h0=0,h1=0;
    for(int j=0;j<s->count;j+=16,src+=9){
        int predictor=src[0]&15,scale=1<<(src[0]>>4);
        check((unsigned)predictor<u32(book+4),"wave predictor");
        const uint8_t *coef=book+8+32*predictor;
        for(int half=0;half<16;half+=8){
            int res[8];
            int16_t *out=s->pcm+j+half;
            for(int k=0;k<8;k++){
                int v=src[1+(half+k)/2];
                v=k&1?v&15:v>>4;
                res[k]=(v>=8?v-16:v)*scale;
                int sum=(int16_t)u16(coef+2*k)*h0+(int16_t)u16(coef+16+2*k)*h1;
                for(int n=0;n<k;n++)sum+=res[n]*(int16_t)u16(coef+16+2*(k-1-n));
                out[k]=clip16(res[k]+(sum>>11));
            }
            h0=out[6];h1=out[7];
        }
    }
    return s;
}
static inline float sample_value(Sample *s,double *cursor,float step){
    if(s->end && *cursor>=s->end)*cursor-=s->end-s->begin;
    int k=(int)*cursor;
    if(k>=s->count)return 0;
    int next=(s->end && k+1==s->end)?s->begin:k+1;
    float f=(float)(*cursor-k);
    *cursor+=step;
    return s->pcm[k]+(s->pcm[next]-s->pcm[k])*f;
}
static const uint8_t *instrument(int base,int index){
    const uint8_t *bank=rom+base,*b=bank+u32(bank+4);
    check((unsigned)index<u16(b) && u32(b+12+index*4)!=0,"instrument index");
    return bank+u32(b+12+index*4);
}
typedef struct {const uint8_t *p,*end,*copy;unsigned left;} Stream;
static unsigned getbyte(Stream *r){
    if(r->left){r->left--;return *r->copy++;}
    check(r->p<r->end,"sequence end");
    unsigned x=*r->p++;
    if(x!=254)return x;
    check(r->p<r->end,"sequence escape");
    if(*r->p==254){r->p++;return 254;}
    check(r->p+3<=r->end,"sequence reference");
    r->copy=r->p-1-u16(r->p);r->left=r->p[2];r->p+=3;
    check(r->copy>=rom+SEQ && r->copy+r->left<=r->end && r->left>0,"sequence copy");
    r->left--;return *r->copy++;
}
static unsigned vlq(Stream *r){
    unsigned v=0;
    for(int i=0;i<4;i++){
        unsigned x=getbyte(r);
        v=(v<<7)|(x&127);
        if(!(x&128))return v;
    }
    check(0,"sequence VLQ");return 0;
}
