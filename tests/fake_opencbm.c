/* Simulated CMD FD drive behind the OpenCBM API, for testing fdcopy without hardware.
 * FAKE_IMG names the "disk" (a raw image file). Other FAKE_* variables inject faults:
 * FAKE_WP write protect, FAKE_BAD=n unreadable block, FAKE_TERR=n corrupt every n-th packet,
 * FAKE_STUCK like a real FD-2000: after a G-P or M-R reply the status is garbage until a command
 * that sets a new status (not M-W, M-E or M-R) arrives,
 * FAKE_NOTREADY=n drive not ready for n commands, FAKE_GARBLE=n garbled status replies ... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char *img; static long len, sys; static char path[512];
static int cur=1, chpart=-1, ptr, lis=-1, tlk=-1, n, fail, wp, trunc_, corrupt;
static unsigned char mem[65536], out[300], cache[1024]; static int olen;
static int cb[16], cp_[16], cpart[16], used[31], sticky, busy, nojob;
/* Mini-6502 nur mit den benoetigten Befehlen; unbekannte brechen ab */
static unsigned char*G_img;static long G_len;
static long addr(int,int,int);static int cur;static int cpart[16];static unsigned char*img;
static void jobs(unsigned char*m){int j;for(j=0;j<31;j++)if(m[0x28+j]&0x80){if(m[0x28+j]==0x80){long a;cpart[0]=cur;a=addr(0,m[0x2800+2*j],m[0x2801+2*j]);if(a<0)m[0x28+j]=0x0A;else{memcpy(m+0x300+j*256,img+a,256);m[0x28+j]=0;}continue;}/* real firmware: $EC/$EE beyond the data area run wild, $FC/$FE use physical addresses */
 {int job=m[0x28+j],ss=m[0x2F01]==3?1024:512,n=G_len/162/ss,t=m[0x2800+2*j],s=m[0x2801+2*j],A=m[0x2860+j]<<8|m[0x2880+j],z=m[0x28A0+j]*ss;long o=((t*2+!!m[0x2840+j])*(long)n+s-1)*ss;
 if((job&0xFD)!=0xFC||getenv("FAKE_NOJOB")){m[0x28+j]=4;continue;}if(t>80||s<1||s+m[0x28A0+j]-1>n||z!=1024)abort();if(job==0xFE)memcpy(G_img+o,m+A,z);else memcpy(m+A,G_img+o,z);}m[0x28+j]=0;}}
void run6502(unsigned char*m,int pc){int a=0,x=0,y=0,c=0,z=0,n=0,t,w=0,ie=0,rs[8],rp=0;long st_=0;
#define NZ(v) (z=!((v)&255),n=((v)>>7)&1)
#define W (m[pc]|m[pc+1]<<8)
#define BR(q) {t=(signed char)m[pc++];if(q)pc+=t;}
 for(;;){if(++st_>40000000)abort();if(ie&&!(++w&63))jobs(m);switch(m[pc++]){
 case 0xD8:break;case 0x58:ie=1;break;case 0x18:c=0;break;case 0x60:if(!rp)return;pc=rs[--rp];break;
 case 0xA9:a=m[pc++];NZ(a);break;case 0xA0:y=m[pc++];NZ(y);break;case 0xA5:a=m[m[pc++]];NZ(a);break;case 0xA4:y=m[m[pc++]];NZ(y);break;case 0xA6:x=m[m[pc++]];NZ(x);break;
 case 0xAD:a=m[W];pc+=2;NZ(a);break;case 0xB1:t=m[pc++];a=m[(m[t]|m[t+1]<<8)+y];NZ(a);break;
 case 0x85:m[m[pc++]]=a;break;case 0x84:m[m[pc++]]=y;break;case 0x8D:m[W]=a;pc+=2;break;case 0x9D:m[W+x]=a;pc+=2;break;
 case 0x45:a^=m[m[pc++]];NZ(a);break;case 0x4A:c=a&1;a>>=1;NZ(a);break;case 0x0A:c=a>>7;a=a<<1&255;NZ(a);break;case 0x2A:t=a>>7;a=(a<<1|c)&255;c=t;NZ(a);break;
 case 0xAA:x=a;NZ(x);break;case 0x8A:a=x;NZ(a);break;case 0xA8:y=a;NZ(y);break;
 case 0xE6:t=m[pc++];m[t]++;NZ(m[t]);break;case 0xC6:t=m[pc++];m[t]--;NZ(m[t]);break;case 0xEE:t=W;pc+=2;m[t]++;NZ(m[t]);break;
 case 0xC9:t=a-m[pc++];c=t>=0;NZ(t);break;case 0x69:a+=m[pc++]+c;c=a>255;a&=255;NZ(a);break;
 case 0x9C:m[W]=0;pc+=2;break;case 0x64:m[m[pc++]]=0;break;case 0x86:m[m[pc++]]=x;break;
 case 0x5D:a^=m[W+x];pc+=2;NZ(a);break;case 0xBD:a=m[W+x];pc+=2;NZ(a);break;case 0x99:m[W+y]=a;pc+=2;break;
 case 0xC8:y=y+1&255;NZ(y);break;case 0xE8:x=x+1&255;NZ(x);break;case 0xA2:x=m[pc++];NZ(x);break;
 case 0x29:a&=m[pc++];NZ(a);break;case 0x49:a^=m[pc++];NZ(a);break;case 0x1A:a=a+1&255;NZ(a);break;
 case 0xC5:t=a-m[m[pc++]];c=t>=0;NZ(t);break;case 0xE4:t=x-m[m[pc++]];c=t>=0;NZ(t);break;case 0xC4:t=y-m[m[pc++]];c=t>=0;NZ(t);break;
 case 0x38:c=1;break;case 0xE5:t=a-m[m[pc++]]-!c;c=t>=0;a=t&255;NZ(a);break;
 case 0x95:m[m[pc++]+x&255]=a;break;case 0xB5:a=m[m[pc++]+x&255];NZ(a);break;
 case 0x20:t=W;pc+=2;rs[rp++]=pc;pc=t;break;
 case 0x30:BR(n)break;case 0xB0:BR(c)break;case 0x90:BR(!c)break;case 0xD0:BR(!z)break;case 0xF0:BR(z)break;case 0x4C:pc=W;break;
 default:fprintf(stderr,"Opcode %02X bei %04X\n",m[pc-1],pc-1);abort();}}}
#define buf (mem+0x300+cb[S]*256)
static void load(void){if(sys)memcpy(cache,img+sys+0x800,1024);}
static int tm_,tn,ton,tor;static unsigned char tb[1100],to[2000];static int nr_;static int dv=0x31;static int stuck,stv,reply;static int isfmt(void){return !sys||!memcmp(img+sys+0x5F0,"CMD FD SERIES",13);}
static void ent(int nr,int t,const char*nm,long st,long sz){unsigned char*e=img+sys+0x800+32*nr;memset(e+2,0,30);e[2]=t;memset(e+5,0xa0,16);memcpy(e+5,nm,strlen(nm)>16?16:strlen(nm));e[21]=st>>16;e[22]=st>>8;e[23]=st;e[29]=sz>>16;e[30]=sz>>8;e[31]=sz;}
static void st(const char*s){olen=sprintf((char*)out,"%s\r",s);}
static unsigned char*e(int p){return cache+32*p;}
static int g(const char*k){char*v=getenv(k);return v?atoi(v):0;}
int cbm_driver_open_ex(void**h,char*a){FILE*f;strcpy(path,getenv("FAKE_IMG"));f=fopen(path,"rb");fseek(f,0,2);len=ftell(f);rewind(f);img=malloc(len);fread(img,1,len,f);fclose(f);
 sys=len==829440?0xC8000:len==1658880?0x190000:len==3317760?0x320000:0;fail=g("FAKE_FAIL");wp=g("FAKE_WP");trunc_=g("FAKE_SHORT");corrupt=g("FAKE_CORRUPT");st("73,CMD FD DOS V1.40 FD4000,00,00");sticky=g("FAKE_STICKY");nojob=g("FAKE_NOJOB");load();memcpy(mem+0xFEA0,getenv("FAKE_ID")?getenv("FAKE_ID"):"CMD FD",6);mem[0x8000]=0x70;mem[0x2F01]=len==829440?2:3;mem[0x2F22]=1;mem[0x2F23]=len==3317760?20:10;*h=(void*)0x123456789ALL;return 0;}
void cbm_driver_close(void*h){if(dv!=0x31){fprintf(stderr,"drive verify left off\n");abort();}FILE*f=fopen(path,"wb");fwrite(img,1,len,f);fclose(f);}
int cbm_open(void*h,unsigned char d,unsigned char s,const char*nm,size_t l){if(d!=8)return 1;
 if(*nm=='#'&&s>=2&&s<15){int n_=l>1?atoi(nm+1):0;if(l==1)while(used[n_])n_++;if(used[n_]){st("70,NO CHANNEL,00,00");return 0;}used[n_]=1;cb[s]=n_;cpart[s]=cur;cp_[s]=0;st("00, OK,00,00");}else st("70,NO CHANNEL,00,00");return 0;}
int cbm_close(void*h,unsigned char d,unsigned char s){if(s>=3&&g("FAKE_HANGCLOSE"))for(;;);if(cpart[s])used[cb[s]]=0;cpart[s]=0;return 0;}
int cbm_listen(void*h,unsigned char d,unsigned char s){if(tm_)abort();if(h!=(void*)0x123456789ALL)abort();if(d!=8)return 1;lis=s;return 0;}
int cbm_talk(void*h,unsigned char d,unsigned char s){if(tm_)abort();if(d!=8)return 1;tlk=s;return 0;}
int cbm_unlisten(void*h){lis=-1;return 0;} int cbm_untalk(void*h){tlk=-1;return 0;}
static long addr(int S,int t,int s){int chpart=cpart[S];static int sp[]={21,19,18,17};
 if(!sys){return t<1||t>80||s>39?-1:((t-1)*40L+s)*256;}
 unsigned char*p=e(chpart);long b=((p[21]<<16)|(p[22]<<8)|p[23])*512L,sz=((p[29]<<16)|(p[30]<<8)|p[31])*512L,o=0;
 if(p[2]==1)o=((t-1)*256L+s)*256;
 else if(p[2]==4||p[2]==5){if(s>39)return -1;o=((t-1)*40L+s)*256;}
 else{int mx=p[2]==3?70:35,i;if(t<1||t>mx)return -1;
  for(i=1;i<=t;i++){int k=(i-1)%35+1,z=sp[k<18?0:k<25?1:k<31?2:3];if(i==t){if(s>=z)return -1;o+=s*256;}else o+=z*256;}}
 return t<1||o+256>sz?-1:b+o;}
int cbm_raw_write(void*h,const char*b,size_t l){int c,d,t,s,p;char z[64]={0};
 if(lis!=15){int S=lis;size_t i;if(!cpart[S])return -1;for(i=0;i<l;i++)buf[cp_[S]++&255]=b[i];return l;}
 if(!memcmp(b,"M-W",3)){int a=(unsigned char)b[3]|(unsigned char)b[4]<<8,k=(unsigned char)b[5],j;if((size_t)k+6!=l)abort();memcpy(mem+a,b+6,k);if(a==0x20&&k==1){if(mem[a]!=0xFA&&mem[a]!=0xF8)abort();fprintf(stderr,"job %02X\n",mem[a]);mem[a]=g("FAKE_JOBERR");busy=g("FAKE_BUSY");return l;}
  for(j=0;j<31;j++)if(mem[0x28+j]&0x80){int c=mem[0x28+j];long blk=(long)mem[0x2800+2*j]<<16|mem[0x2801+2*j]<<8|mem[0x2840+j],A=mem[0x2860+j]<<8|mem[0x2880+j],z=mem[0x28A0+j]*512;
   if(!used[j]||blk*512+z>len||z%1024||nojob)mem[0x28+j]=0x04;else{if(c==0xEC)memcpy(mem+A,img+blk*512,z);else if(c==0xEE)memcpy(img+blk*512,mem+A,z);else abort();mem[0x28+j]=0;}}
  return l;}
 if(!memcmp(b,"M-E",3)&&mem[0x3800]==0x78){tm_=1;tn=0;ton=tor=0;return l;}
 if(!memcmp(b,"M-E",3)){int j=mem[0x31]-0x28,i,k,x=0;long blk=(long)mem[0x3b00]<<16|mem[0x3b01]<<8|mem[0x3b02];extern void run6502(unsigned char*,int);
  if(mem[0x3800]!=0xD8)abort();G_img=img;G_len=len;run6502(mem,0x3800);st("00, OK,00,00");return l;}
 if(!memcmp(b,"M-R",3)){stuck=0;reply=1;int a=(unsigned char)b[3]|(unsigned char)b[4]<<8;olen=(unsigned char)b[5];memcpy(out,mem+a,olen);out[olen++]=13;return l;}
 if(*b=='N'){char w[80]={0},*q,nm[20]={0};int nr=atoi(b+1),i;long full=sys/512;memcpy(w,b,l);if(nr==0)nr=cur;
  if(wp){st("26,WRITE PROTECT ON,00,00");return l;}
  q=strchr(w,':');sscanf(q+1,"%16[^,]",nm);q=strrchr(w,',');busy=g("FAKE_BUSY");
  if(strlen(q)==3&&strcmp(q,",81")){if(!isfmt()||!e(nr)[2]){st("77,SELECTED PARTITION ILLEGAL,00,00");return l;}st("00, OK,00,00");return l;}
  if(!strcmp(q,",81")){if(sys)abort();memset(img,0,len);st("00, OK,00,00");return l;}
  if((q[1]=='E')!=(sys==0x320000)){st("75,FORMAT ERROR,00,00");return l;}
  memset(img,0,len);memcpy(img+sys+0x5F0,"CMD FD SERIES   ",16);ent(0,255,"SYSTEM",0,0);
  for(i=0;i<4;i++){img[sys+0x800+i*256]=i<3;img[sys+0x801+i*256]=i<3?i+1:255;}
  if(q[3]=='8')for(i=0;i<full/1600;i++)ent(i+1,4,nm,i*1600,1600);else ent(1,1,nm,0,full/128*128);
  load();cur=1;st("00, OK,00,00");return l;}
 memcpy(z,b,l<63?l:63);if(stuck&&memcmp(z,"M-",2)&&memcmp(z,"G-P",3))stuck=0;
 if(!memcmp(z,"G-P",3)){stuck=0;reply=1;int q=(unsigned char)z[3];if(l==4)q=255;else if(q>31&&q<255){olen=31;memset(out,0,30);out[30]=13;return l;}if(q==255)q=sys?cur:0;olen=31;memset(out,0,31);
  if(sys){memcpy(out+3,e(q)+5,16);out[0]=e(q)[2];out[2]=q;memcpy(out+19,e(q)+21,3);memcpy(out+27,e(q)+29,3);}
  out[1]=(!isfmt()||nr_)?0x80:0xE0|(sys==0x320000?4:sys==0x190000?2:1)|(sys?0:0x10);out[30]=13;return l;}
 if(sscanf(z,"CP%d",&p)==1){char m[64];if(!e(p)[2]){st("77,SELECTED PARTITION ILLEGAL,00,00");return l;}cur=p;sprintf(m,"02,PARTITION SELECTED,%02d,00",p);st(m);return l;}
 if(!memcmp(z,"U0>V",4)){dv=z[4];st("00, OK,00,00");return l;}
 if(!memcmp(z,"UI",2)){memset(used,0,sizeof used);memset(cpart,0,sizeof cpart);cur=1;st("73,CMD FD DOS V1.40 FD4000,00,00");return l;}
 if(*z=='I'){static int ni;if(++ni<=g("FAKE_NOTREADY")){nr_=1;st("74,DRIVE NOT READY,00,00");return l;}nr_=0;if(g("FAKE_BADBAM")){st("20,READ ERROR,01,02");return l;}if(!g("FAKE_LEAK")){memset(used,0,sizeof used);memset(cpart,0,sizeof cpart);}if(mem[0x3800]==0xD8&&g("FAKE_HANGI"))for(;;);if(!isfmt()){st("74,DRIVE NOT READY,00,00");return l;}if(sticky)sticky--;else load();st("00, OK,00,00");return l;}
 if(sscanf(z,"B-P %d %d",&c,&p)==2){cp_[c]=p;st("00, OK,00,00");return l;}
 if(sscanf(z,"U1 %d %d %d %d",&c,&d,&t,&s)==4||sscanf(z,"U2 %d %d %d %d",&c,&d,&t,&s)==4){long a;int S=c;
  if(!cpart[S]){st("70,NO CHANNEL,00,00");return l;}
  a=addr(S,t,s);if(a<0){st("66,ILLEGAL TRACK OR SECTOR,00,00");return l;}
  if(fail&&++n%fail==0){st("20,READ ERROR,01,01");return l;}
  if(z[1]=='1'){memcpy(buf,img+a,256);cp_[S]=0;}
  else{if(wp){st("26,WRITE PROTECT ON,00,00");return l;}if(!(g("FAKE_LOST0")==2&&t==1&&s==0))memcpy(img+a,buf,256);if(corrupt&&++n==corrupt)img[a]^=1;}
  st("00, OK,00,00");return l;}
 st("30,SYNTAX ERROR,00,00");return l;}
int cbm_raw_read(void*h,void*b,size_t l){if(tlk==15&&stuck){*(unsigned char*)b=stv;stv=stv<<1&255;return 1;}if(tlk==15&&reply){reply=0;if(g("FAKE_STUCK")){stuck=1;stv=0x1A;}}if(tlk!=15){int S=tlk;size_t i;if(trunc_&&++n%trunc_==0)return 100;for(i=0;i<l;i++)((char*)b)[i]=buf[cp_[S]++&255];return l;}
 if(busy){busy--;return -1;}
 {static int q;int k,G=g("FAKE_GARBLE");static int zz,yy;int Z=g("FAKE_ZERO");if(Z&&!yy&&++zz%Z==0){yy=2;}if(yy){if(--yy)return 0;}if(G&&++q%G==0){*(char*)b=0x1A;return 1;}
  k=olen<(int)l?olen:(int)l;memcpy(b,out,k);if(g("FAKE_EDGE")&&olen==(int)l){out[0]=0x1A;olen=1;return k;}st("00, OK,00,00");return k;}}

static int atnl,clkl;
int cbm_iec_get(void*h,int l){return l==2?tm_&&!g("FAKE_NOTURBO"):0;}
void cbm_iec_set(void*h,int l){if(l==4)atnl=1;} void cbm_iec_release(void*h,int l){if(l==4){atnl=0;if(tm_==2){tm_=0;st("00, OK,00,00");}}}
static int s2w(void*h,const unsigned char*d,unsigned n){static int pk;unsigned i,v,c1=0,c2=0,k;if(tm_!=1||!atnl)abort();
 if(tn+n>sizeof tb)abort();memcpy(tb+tn,d,n);tn+=n;
 if(tn>=4&&tb[0]==0){if(tn!=4)abort();tm_=2;to[0]=0;ton=1;tor=0;tn=0;return n;}
 if(tn>=4&&tb[0]==3){static int rk;if(tn!=4||ton!=tor)abort();tn=0;tor=0;ton=1;to[0]=0;for(i=0;i<tb[3];i++){long a;cpart[0]=cur;a=addr(0,tb[1],tb[2]+i);if(a<0||(g("FAKE_BAD")&&a/256==g("FAKE_BAD"))){to[0]=4;return n;}memcpy(to+1+i*256,img+a,256);}
  for(i=0;i<tb[3]*256;i++){v=c1+to[1+i];c1=v&255;c2=(c2+c1+(v>>8))&255;}ton=3+tb[3]*256;to[ton-2]=c1;to[ton-1]=c2;if(g("FAKE_TERR")&&++rk%g("FAKE_TERR")==0)to[5]^=1;return n;}
 k=tb[3];if(k<1||k>4)abort();if(tn<(int)(6+k*256))return n;if(tn!=(int)(6+k*256))abort();tn=0;
 for(i=0;i<k*256;i++){v=c1+tb[4+i];c1=v&255;c2=(c2+c1+(v>>8))&255;}
 if(ton!=tor)abort();ton=1;tor=0;to[0]=(c1!=tb[4+i]||c2!=tb[5+i])?0xF0:0;
 if(g("FAKE_TERR")&&++pk%g("FAKE_TERR")==0){to[0]=tb[0]==1?0xF0:0;if(tb[0]==1)return n;}
 if(to[0])return n;
 if(tb[0]==2){memcpy(to+1,tb+4,k*256);ton=1+k*256;return n;}
 for(i=0;i<k;i++){long a;cpart[0]=cur;a=addr(0,tb[1],tb[2]+i);if(a<0){to[0]=0x0A;break;}if(wp){to[0]=8;break;}if(!(g("FAKE_LOST0")&&tb[1]==1&&tb[2]+i==0))memcpy(img+a,tb+4+i*256,256);}
 return n;}
static int s2r(void*h,unsigned char*d,unsigned n){if(!tm_||tor+(int)n>ton)abort();memcpy(d,to+tor,n);tor+=n;return n;}
void*cbm_get_plugin_function_address(const char*n){return !strcmp(n,"opencbm_plugin_s2_read_n")?(void*)s2r:!strcmp(n,"opencbm_plugin_s2_write_n")?(void*)s2w:0;}
