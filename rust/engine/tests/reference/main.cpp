// Génère les traces de référence avec le moteur C++ d'origine.
//   reference e <graine> <scénarios> <blocs> > engine.txt
//   reference c <graine> <scénarios> <blocs> > clock.txt
//   reference p <graine> <lignes> > noise.txt
#include <JuceHeader.h>
#include "../../../../Source/Engine/NdlrEngine.h"
#include "../../../../Source/Engine/MidiClockTransport.h"
#include "../../../../Source/Engine/DronePattern.h"
#include "../../../../Source/Engine/PerlinNoise.h"
#include "../../../../Source/Engine/TimingUtilities.h"
#include <random>
#include <memory>
std::array<int,460> V{};
std::mt19937 rng;
int R(int a,int b){ return a + (int)(rng()%(unsigned)(b-a+1)); }
bool P(int pct){ return R(1,100)<=pct; }
struct Rg{int i,a,b;};
void set(int i,int v){ if(V[i]!=v){V[i]=v; printf("s %d %d\n",i,v);} }
std::vector<Rg> ranges;
void motifRanges(int b){
  int k[][2]={{0,1},{6,17},{1,16},{0,5},{1,127},{1,3},{0,25},{0,100},{0,2},{0,4},{4,32},{0,2},{0,1},{1,16},{-15,15},{0,1},{0,20},{0,10},{1,10}};
  for(int i=0;i<19;i++) ranges.push_back({b+i,k[i][0],k[i][1]});
}
int chord(){ int c; int t=R(0,3); if(t==0) return -1;
  if(t==1) c=R(0,1)*64+R(0,13)*4+R(0,2);
  else { ndlr::sequencer::PanelChord p; p.degree=R(0,6); p.colourMode=R(0,1); p.type=p.colourMode?R(0,33):R(0,11); p.eleventh=R(0,1); c=encodePanelChord(p);} 
  if(P(30)) c=ndlr::sequencer::withTonality(c,R(0,11),R(0,14)); return c; }
void init(){
  ranges={{0,0,11},{1,0,14},{2,0,6},{3,0,11},{4,0,5},{5,0,1},{6,0,33},{7,0,1},{9,300,2900},
   {12,0,1},{13,0,1},{14,1,2},{15,1,16},{16,0,16},{17,0,15},{18,-1,15},{19,0,1},{20,1,999},{21,0,8},
   {22,0,100},{23,0,100},{24,0,100},{25,0,100},{26,0,100},{27,0,100},{28,0,100},{29,0,100},{30,2,16},{31,0,6},{32,0,5},
   {350,0,1},{351,0,3},{352,0,3},{353,0,3},{354,6,16},{355,1,16},{356,1,127},{357,1,3},
   {440,0,1},{441,0,10},{442,0,3},{443,-2,2},{444,1,127},{445,1,3},{446,0,1},{447,10,17},{448,0,1},{449,0,1}};
  motifRanges(50); motifRanges(200);
}
void setAt(Rg r){ set(r.i,R(r.a,r.b)); }
void arrays(){
  for(int m=0;m<2;m++){int b=50+150*m;
    for(int i=0;i<32;i++){ set(b+20+i,P(70)?1:R(0,2)); set(b+52+i,R(1,127)); set(b+84+i,P(70)?1:R(1,4)); }
    for(int i=0;i<16;i++){ set(b+116+i,R(1,60)); set(b+132+i,P(30)?127:R(5,127)); } }
  for(int i=0;i<16;i++){ set(360+i,P(75)?1:2); set(376+i,R(1,127)); set(392+i,P(30)?127:R(5,127)); set(408+i,P(70)?0:R(0,15)); set(424+i,P(40)?0:R(0,126)); set(33+i,chord()); }
}
NdlrEngine::MotifSettings motif(int b){ NdlrEngine::MotifSettings s; s.enabled=V[b];s.divisionIndex=V[b+1];s.length=V[b+2];s.variation=V[b+3];s.velocity=V[b+4];s.midiChannel=V[b+5];s.pattern=V[b+6];s.patternAmplitude=V[b+7];s.patternType=V[b+8];s.position=V[b+9];s.rhythmLength=V[b+10];s.ratchetVelocityMode=V[b+11];s.rhythmMode=V[b+12];s.euclideanPulses=V[b+13];s.rotation=V[b+14];s.customPattern=V[b+15];s.customPatternSource=V[b+16];s.humanize=V[b+17];s.accent=V[b+18];
 for(int i=0;i<32;i++){s.rhythmState[i]=V[b+20+i];s.rhythmVelocity[i]=V[b+52+i];s.rhythmRatchet[i]=V[b+84+i];}
 for(int i=0;i<16;i++){s.patternSteps[i]=V[b+116+i];s.patternGates[i]=V[b+132+i];} return s;}
void hex(const juce::MidiMessage& m,int o){ printf("e %d ",o); for(int i=0;i<m.getRawDataSize();i++)printf("%02x",m.getRawData()[i]); printf("\n"); }
void scenario(int seed,int blocks){
  rng.seed(seed); printf("n %d\n",seed);
  V.fill(0); auto e=std::make_unique<NdlrEngine>(); e->prepare(48000);
  const int mode=seed%5; // 4: position externe
  for(auto r:ranges) setAt(r); arrays();
  if(P(60)) set(12,P(50)?1:0);
  set(350,1); set(440,1); set(50,1); set(200,P(50)); set(8,1);
  double ext=0;
  for(int b=0;b<blocks;b++){
    if(P(6)) { int n=R(1,3); while(n--) setAt(ranges[rng()%ranges.size()]); }
    if(P(1)) arrays();
    if(P(1)) set(8,1-V[8]);
    if(!V[8]&&P(20)) set(8,1);
    if(P(2)) { bool ok=e->rateHarmonicTransition(1,.3,.01); printf("r %d\n",ok); 
      printf("k %d\n",e->getHarmonicMemory().count()); }
    const int ns= mode==0?64:mode==1?256:mode==2?480:mode==3?1024:512;
    NdlrEngine::HarmonySettings h; h.root=V[0];h.scale=V[1];h.degree=V[2];h.chordType=V[3];h.triggerCounter=V[4];h.colourMode=V[5];h.chromaticType=V[6];h.playEleventh=V[7];
    ndlr::sequencer::Settings q; q.enabled=V[12];q.hold=V[13];q.gridBars=V[14];q.steps=V[15];q.pulses=V[16];q.rotation=V[17];q.manualStep=V[18];q.useHarmonicEngine=V[19];q.seed=V[20];q.harmonicLoop=V[21];
    q.harmonic={V[22],V[23],V[24],V[25],V[26],V[27],V[28],V[29],V[30]}; for(int i=0;i<16;i++)q.chords[i]=V[33+i];
    e->setHarmonySequencer(q,V[31],V[32]);
    auto m1=motif(50),m2=motif(200);
    NdlrEngine::DroneSettings d; d.enabled=V[350];d.position=V[351];d.type=V[352];d.source=V[353];d.divisionIndex=V[354];d.patternLength=V[355];d.velocity=V[356];d.midiChannel=V[357];
    for(int i=0;i<16;i++){d.patternState[i]=V[360+i];d.patternVelocity[i]=V[376+i];d.patternGate[i]=V[392+i];d.patternExtension[i]=V[408+i];d.patternModifier[i]=V[424+i];}
    NdlrEngine::PadSettings p; p.enabled=V[440];p.voicing=V[441];p.inversion=V[442];p.registerOctaves=V[443];p.velocity=V[444];p.midiChannel=V[445];p.strum=V[446];p.strumDivision=V[447];p.group=V[448];p.voiceLeading=V[449];
    juce::MidiBuffer midi; juce::AudioPlayHead::PositionInfo pos; bool host=mode==4;
    if(host){ if(P(1)){ ext=R(0,64)/4.0; printf("x %d\n",(int)(ext*4)); } pos.setPpqPosition(ext); pos.setBpm(V[9]/10.0); pos.setIsPlaying(V[8]); }
    e->process(midi,ns,pos,host,{(bool)V[8],V[9]/10.0},h,m1,m2,d,p);
    if(host&&V[8]) ext+=ns*(V[9]/10.0)/(60.0*48000);
    printf("b %d %d\n",ns,host);
    for(auto m:midi) hex(m.getMessage(),m.samplePosition);
    if(P(3)){ printf("p %d %d %d %d %d %d |",e->getSequencerStep(),e->getSoundingStep(),e->getSequencerEngineChord(),e->getHarmonicLoopPosition(),e->getMotif1Step(),e->getDronePatternStep()); for(int i=0;i<8;i++)printf(" %d",e->getSequencerPreview(i)); printf("\n");
      auto hh=h; int c=P(50)?V[33]:-1; NdlrEngine::applyStepChord(c,hh); printf("c %d %s\n",c,NdlrEngine::chordName(hh).toRawUTF8()); }
  }
}
void clockScenario(int seed,int blocks){ rng.seed(seed); printf("n %d\n",seed);
  ndlr::MidiClockTransport t; t.prepare(48000); double next=100; double bpm=R(400,2400)/10.0; int64_t pos=0; bool on=true,silent=false; bool out=true, play=false; double ppq=0;
  for(int b=0;b<blocks;b++){ int ns=512; juce::MidiBuffer in; if(P(1))bpm=R(400,2400)/10.0; if(P(1))silent=!silent; if(P(1))on=!on;
    double iv=48000*60/(bpm*24);
    while(next<pos+ns){ if(!silent) in.addEvent(juce::MidiMessage::midiClock(),(int)juce::jmax(0.0,next-pos)); next+=iv; }
    if(P(2)){ int k=R(0,3); auto m=k==0?juce::MidiMessage::midiStart():k==1?juce::MidiMessage::midiStop():k==2?juce::MidiMessage::midiContinue():juce::MidiMessage::songPositionPointer(R(0,500)); in.addEvent(m,R(0,511)); }
    for(auto m:in){ printf("i %d ",m.samplePosition); auto mm=m.getMessage(); for(int i=0;i<mm.getRawDataSize();i++)printf("%02x",mm.getRawData()[i]); printf("\n"); }
    auto s=t.processInput(in,ns,on);
    printf("t %d %d %d %d %d %.9f %.9f\n",on,s.detected,s.running,s.startedThisBlock,s.stoppedThisBlock,s.ppq,s.bpm);
    if(P(1))out=!out; if(P(2)){play=!play; if(play)ppq=0;}
    juce::MidiBuffer o; t.appendOutput(o,in,ns,out,false,play,0,bpm,false);
    printf("o %d %d %.17g\n",out,play,bpm); for(auto m:o)hex(m.getMessage(),m.samplePosition);
    if(play) ppq+=ns*bpm/(60.0*48000);
    pos+=ns; }
}
void noiseLines(int seed,int count){ rng.seed(seed); ndlr::PerlinNoise n;
  while(count--){ int v[12]={R(1,999),R(0,15),R(0,1),R(0,2)*20+20,R(1,1000),R(1,1000),R(1,100),R(10,80),R(0,100),R(1,100),R(1,100),R(0,100)}; n.setSeed(v[0]);
    printf("p"); for(int i=0;i<12;i++)printf(" %d",v[i]);
    printf(" %d\n",n.patternValue(v[1],16,v[2],v[3],(float)v[4],(float)v[5],(float)v[6],(float)v[7],(float)v[8],1.0f+(float)v[9]*0.035f,0.2f+(float)v[10]*0.0055f,(float)v[11]/100.0f));
    uint64_t c=rng(); uint64_t l=rng()%8; int pr=R(0,100); printf("t %llu %llu %d %.9g %d\n",(unsigned long long)c,(unsigned long long)l,pr,ndlr::timing::randomValue(c,l),ndlr::timing::probabilityGate(c,l,pr)); } }
int main(int c,char**v){
  if(c<4) return 1;
  init(); const int seed=atoi(v[2]),count=atoi(v[3]),blocks=c>4?atoi(v[4]):0;
  if(v[1][0]=='p') noiseLines(seed,count);
  else for(int s=seed;s<seed+count;s++) v[1][0]=='c'?clockScenario(s,blocks):scenario(s,blocks);
}
