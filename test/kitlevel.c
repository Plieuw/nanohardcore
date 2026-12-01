#include <stdio.h>
#include <math.h>
/* kit mix levels against the BD (909 style): peak and short-term K-weighted loudness per voice */
#include "../dsp/chain.h"
static Chain c;
int main(void){
  int notes[]={36,38,41,45,48,39,37,42,46,49,51,56}; const char*nm[]={"BD","SD","LT","MT","HT","CP","RS","CH","OH","CRASH","RIDE","CB"};
  double ref=0;
  for(int ni=0;ni<12;ni++){
    chain_init(&c,48000); c.grace_left=0; c.wet_g=1.f;
    chain_midi(&c,0xB0,SEQ_CC_MIDI_OUT,0); chain_midi(&c,0xB0,SEQ_CC_CLK_IN,0); chain_midi(&c,0xB0,SEQ_CC_CLK_MIDI,0);
    static float in[64],L[64],R[64]; for(int b=0;b<40;b++) chain_process(&c,in,L,R,64);
    chain_midi(&c,0x99,notes[ni],100);
    static float o[48000]; int n=0; for(int b=0;b<750;b++){ chain_process(&c,in,L,R,64); for(int i=0;i<64;i++) o[n++]=L[i]; }
    /* K-weighting (BS.1770, 48 kHz): shelf + high-pass */
    static float k[48000]; double x1=0,x2=0,y1=0,y2=0,u1=0,u2=0,z1=0,z2=0;
    for(int i=0;i<n;i++){ double x=o[i];
      double y=1.53512485958697*x-2.69169618940638*x1+1.19839281085285*x2+1.69065929318241*y1-0.73248077421585*y2; x2=x1;x1=x;y2=y1;y1=y;
      double z=y-2*u1+u2+1.99004745483398*z1-0.99007225036621*z2; u2=u1;u1=y;z2=z1;z1=z; k[i]=(float)z; }
    double pk=0, best=0, kb=0; for(int i=0;i<n;i++) if(fabs(o[i])>pk) pk=fabs(o[i]);
    { int W=4800; for(int s=0;s+W<n;s+=240){ double e=0; for(int i=s;i<s+W;i++) e+=k[i]*k[i]; e=sqrt(e/W); if(e>kb) kb=e; } }
    int W=2400; for(int s=0;s+W<n;s+=240){ double e=0; for(int i=s;i<s+W;i++) e+=o[i]*o[i]; e=sqrt(e/W); if(e>best) best=e; }  /* loudest 50 ms */
    static double refk; if(ni==0){ ref=best; refk=kb; }
    static double bdpk; if(ni==0) bdpk=pk;
    printf("lvl %s peak_rel %+.1f k_rel %+.1f\n",nm[ni],20*log10(pk/bdpk),20*log10(kb/refk));
  }
}
