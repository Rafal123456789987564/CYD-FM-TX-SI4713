#include <Arduino.h>
#include <initializer_list>
#include <cstring>
#include <cstdlib>
#include <Wire.h>
#include <SPI.h>
#include <Preferences.h>
#include <XPT2046_Touchscreen.h>
#include <math.h>
#include <driver/i2s.h>
#include <driver/adc.h>
#ifdef CYD_LGFX
#include "cyd_lgfx.h"
CydDisplay lcd;
#else
#include <TFT_eSPI.h>
TFT_eSPI lcd(320,240);
#endif
extern "C" { uint32_t cydLcdSpiHz=10000000u; }
// LovyanGFX 1.2.7 accepts an IFont pointer, not a numeric font ID for textWidth.
static int textWidth2(const String &s) {
#ifdef CYD_LGFX
  return lcd.textWidth(s.c_str(), &lgfx::fonts::Font2);
#else
  return lcd.textWidth(s.c_str(), 2);
#endif
}
SPIClass touchBus(VSPI); XPT2046_Touchscreen touch(33);
constexpr int SDA_PIN=19,SCL_PIN=18,RST_PIN=23;
constexpr uint16_t BG=TFT_BLACK,PANEL=0x2148,GREEN=0x87E0,DARK=0x1082,BORDER=0x4A69;
struct Cal { float ax,bx,cx,ay,by,cy; } cal{};
struct OldStation { uint16_t frequency; char name[9]; };
struct OldConfig { uint32_t magic=0x54583102; int freq=1960,power=88,rotation=0; bool stereo=true,muted=false,calibrated=false; uint16_t pi=0x1234; char ps[9]="CYD FM",rt[65]="CYD FM TRANSMITTER"; Cal cal{}; uint8_t count=0; OldStation list[24]{}; };
struct Station { uint16_t frequency=1960; char name[9]={}; char rt[65]={}; uint16_t pi=0x1234; uint8_t power=88; bool stereo=true,muted=false; };
struct Config { uint32_t magic=0x54583103; int freq=1960,power=88,rotation=0; bool stereo=true,muted=false,calibrated=false; uint16_t pi=0x1234; char ps[9]="CYD FM",rt[65]="CYD FM TRANSMITTER"; Cal cal{}; uint8_t count=0; int8_t active=-1; Station list[24]{}; } cfg;
Preferences prefs; bool eepromOK=false,calValid=false,settings=false,returnToSettings=false,held=false,lcdTest=false;
int rotation=0,selected=-1,listTop=0; bool online=false,txOn=false; uint8_t addr=0,ab=0; int inputDb=-127; uint8_t asq=0; String err="OFFLINE"; uint32_t saveAt=0; bool pendingSave=false;
void layout(); void showSettings(); void saveConfig(); void drawLcdTest();
const int tx[5]={24,295,295,24,160}, ty[5]={24,24,215,215,120};
float rx[5],ry[5]; int cp=0; bool calibrating=false,calDown=false,waitRelease=true;
uint32_t calStart=0,calPollAt=0,releaseAt=0,pointAt=0; int samples=0; float sumX=0,sumY=0;
void textField(int y,int h,const String &v,uint16_t color,int font){
  lcd.fillRect(0,y,320,h,BG); lcd.setTextColor(color,BG);lcd.setTextPadding(0);
  lcd.drawCentreString(v,160,y+(h-lcd.fontHeight(font))/2,font);
}
void button(int x,int y,int w,int h,const char* label){
  lcd.fillRoundRect(x,y,w,h,5,PANEL); lcd.setTextColor(TFT_WHITE,PANEL);lcd.setTextPadding(0);
  lcd.drawCentreString(label,x+w/2,y+(h-lcd.fontHeight(2))/2,2);
}
bool validCal(const Cal &c){
  return isfinite(c.ax)&&isfinite(c.bx)&&isfinite(c.cx)&&isfinite(c.ay)&&isfinite(c.by)&&isfinite(c.cy)
    && fabsf(c.ax*c.by-c.bx*c.ay)>0.00001f;
}
void saveConfig(){if(!eepromOK){Serial.println("NVS unavailable");return;}cfg.cal=cal;cfg.calibrated=calValid;cfg.rotation=rotation;size_t n=prefs.putBytes("config5",&cfg,sizeof cfg);if(n!=sizeof cfg)Serial.println("NVS WRITE FAILED");else Serial.printf("NVS saved: %u presets\n",cfg.count);pendingSave=false;}
bool deferRepeatSave=false;
void queueSave(){if(deferRepeatSave){pendingSave=true;saveAt=millis();}else saveConfig();}
// New key preserves V1-V4 settings as a rollback backup.
template<class T> bool readConfig(const char *key,T &c){return eepromOK&&prefs.getBytesLength(key)==sizeof c&&prefs.getBytes(key,&c,sizeof c)==sizeof c;}
bool validConfig(const Config &c){
 if(c.magic!=0x54583103u||c.freq<1750||c.freq>2160||c.power<88||c.power>115||c.count>24||(c.rotation!=0&&c.rotation!=2)||c.active < -1||c.active>=int(c.count))return false;
 for(int i=0;i<c.count;i++)if(c.list[i].frequency<1750||c.list[i].frequency>2160||c.list[i].power<88||c.list[i].power>115)return false;
 return true;
}
bool validOld(const OldConfig &c,bool legacy){
 const int lo=legacy?875:1750,hi=legacy?1080:2160;
 if(c.magic!=(legacy?0x54583101u:0x54583102u)||c.freq<lo||c.freq>hi||c.power<88||c.power>115||c.count>24||(c.rotation!=0&&c.rotation!=2))return false;
 for(int i=0;i<c.count;i++)if(c.list[i].frequency<lo||c.list[i].frequency>hi)return false;
 return true;
}
void loadConfig(){
 eepromOK=prefs.begin("cydfmtx",false);Config c;bool migrated=false;
 if(readConfig("config5",c)&&validConfig(c))cfg=c;
 else {
  OldConfig o;bool legacy=false;
  if(!(readConfig("config50",o)&&validOld(o,false))){legacy=true;if(!(readConfig("config",o)&&validOld(o,true)))return;}
  cfg.freq=o.freq*(legacy?2:1);cfg.power=o.power;cfg.rotation=o.rotation;cfg.stereo=o.stereo;cfg.muted=o.muted;cfg.calibrated=o.calibrated;cfg.pi=o.pi;memcpy(cfg.ps,o.ps,9);memcpy(cfg.rt,o.rt,65);cfg.cal=o.cal;cfg.count=o.count;
  for(int i=0;i<cfg.count;i++){auto &p=cfg.list[i];p.frequency=o.list[i].frequency*(legacy?2:1);memcpy(p.name,o.list[i].name,9);memcpy(p.rt,o.rt,65);p.power=o.power;p.pi=o.pi;p.stereo=o.stereo;p.muted=o.muted;}
  migrated=true;
 }
 cfg.ps[8]=0;cfg.rt[64]=0;for(auto &p:cfg.list){p.name[8]=0;p.rt[64]=0;}
 rotation=cfg.rotation;cal=cfg.cal;calValid=cfg.calibrated&&validCal(cal);
 if(cfg.active>=0&&cfg.list[cfg.active].frequency!=cfg.freq)cfg.active=-1;
 if(migrated){Serial.println("V5 migration: previous presets inherited global RT, power, PI and audio settings; old NVS retained");saveConfig();}
}
void syncActivePower(){if(cfg.active>=0&&cfg.active<cfg.count&&cfg.list[cfg.active].frequency==cfg.freq){auto &p=cfg.list[cfg.active];p.power=cfg.power;p.stereo=cfg.stereo;p.muted=cfg.muted;}}
String freqText(int channel){char b[12];snprintf(b,sizeof b,"%d.%02d",channel/20,(channel%20)*5);return String(b);}
// Bounded I2C command/status transport. Fail closed by holding reset low.
bool wantTX=true,optionalCommand=false,rdsOK=false; int actualPower=-1,actualFreq=-1; uint8_t lastCmd=0; uint16_t lastProp=0;
bool fail(const String &why){Serial.printf("SI4713 ERROR cmd=%02X prop=%04X optional=%d: %s\n",lastCmd,lastProp,optionalCommand,why.c_str());if(!optionalCommand){err=why;digitalWrite(RST_PIN,LOW);online=false;txOn=false;actualPower=actualFreq=-1;}return false;}
bool readBytes(uint8_t *out,uint8_t n){if(Wire.requestFrom((uint8_t)addr,(uint8_t)n)!=n)return false;for(uint8_t i=0;i<n;i++)out[i]=Wire.read();return true;}
bool waitStatus(uint8_t mask,uint32_t timeout=500){uint32_t t=millis();do{uint8_t st;if(!readBytes(&st,1))return fail("I2C read");if(st&0x40)return fail("Command ERR");if((st&mask)==mask)return true;vTaskDelay(1);}while(millis()-t<timeout);return fail("CTS/STC timeout");}
bool cmd(std::initializer_list<uint8_t> a,uint8_t *out=nullptr,uint8_t n=0,uint32_t timeout=500){lastCmd=*a.begin();Wire.beginTransmission(addr);for(auto b:a)Wire.write(b);if(Wire.endTransmission())return fail("I2C write");if(!waitStatus(0x80,timeout))return false;if(n&&!readBytes(out,n))return fail("Response read");return true;}
bool prop(uint16_t p,uint16_t v){lastProp=p;return cmd({0x12,0,uint8_t(p>>8),uint8_t(p),uint8_t(v>>8),uint8_t(v)});}
bool readTune(bool ack=false){uint8_t b[8];if(!cmd({0x33,uint8_t(ack)},b,8))return false;actualFreq=(b[2]<<8)|b[3];actualPower=b[5];txOn=actualPower>0;Serial.printf("RF actual=%d kHz power=%d dBuV antcap=%u TX=%s\n",actualFreq*10,actualPower,b[6],txOn?"ON":"OFF");return true;}
bool tuneStatus(){uint32_t t=millis();do{uint8_t st=0;if(!cmd({0x14},&st,1))return false;if(st&1)return readTune(true);vTaskDelay(pdMS_TO_TICKS(10));}while(millis()-t<2000);return fail("STC timeout");}
bool setPower(int p){if(!cmd({0x31,0,0,uint8_t(p),0}))return false;if(!tuneStatus())return false;if((p>0)!=(actualPower>0))return fail("RF power mismatch");return true;}
bool tune(){uint16_t f=cfg.freq*5;return cmd({0x30,0,uint8_t(f>>8),uint8_t(f)})&&tuneStatus()&&((actualFreq==f)||fail("RF frequency mismatch"));}
// Analog audio sensitivity is a global hardware setting, separate from RF power.
// 0 = LINE, 1 = MIC, 2 = MIC MAX. Keep V6 NVS key for rollback.
uint8_t audioMode=1;
const char* audioModeLabel(){return audioMode==2?"MIC MAX +20dB":audioMode==1?"MIC 190mV":"LINE 636mV";}
uint16_t inputSetting(){return audioMode?0x00BE:0x327C;} // 190 / 636 mV peak (AN332)
bool getProperty(uint16_t p,uint16_t &v){uint8_t b[4];lastProp=p;if(!cmd({0x13,0,uint8_t(p>>8),uint8_t(p)},b,4))return false;v=(uint16_t(b[2])<<8)|b[3];return true;}
bool applyInputLevel(){
 if(!online)return false;
 bool old=optionalCommand;optionalCommand=true;
 uint16_t readback=0,comp=0,gain=0,threshold=0;
 const bool maxMic=audioMode==2;
 const uint16_t targetComp=maxMic?3:2; // limiter always ON; compressor only in MAX
 const uint16_t targetGain=maxMic?20:15;
 const uint16_t targetThreshold=maxMic?uint16_t(-30):uint16_t(-40);
 bool ok=prop(0x2200,2)&&prop(0x2104,inputSetting())&&prop(0x2204,targetGain)&&prop(0x2201,targetThreshold)&&prop(0x2200,targetComp);
 ok=getProperty(0x2104,readback)&&getProperty(0x2200,comp)&&getProperty(0x2204,gain)&&getProperty(0x2201,threshold)&&readback==inputSetting()&&comp==targetComp&&gain==targetGain&&threshold==targetThreshold&&ok;
 optionalCommand=old;
 Serial.printf("AUDIO input=%s requested=%04X read=%04X ACOMP=%u GAIN=%u THRESHOLD=%d %s\n",audioModeLabel(),inputSetting(),readback,comp,gain,int(int16_t(threshold)),ok?"OK":"ERROR");return ok;
}
void audioDiag(){if(!online){Serial.println("AUDIO offline");return;}bool old=optionalCommand;optionalCommand=true;uint16_t level=0,mute=0,components=0,dev=0,comp=0,gain=0,threshold=0;bool a=getProperty(0x2104,level),b=getProperty(0x2105,mute),c=getProperty(0x2100,components),d=getProperty(0x2101,dev);bool f=getProperty(0x2200,comp),g=getProperty(0x2204,gain),h=getProperty(0x2201,threshold);uint8_t q[5]={};bool e=cmd({0x34,1},q,5);optionalCommand=old;if(e){asq=q[1];inputDb=(int8_t)q[4];}Serial.printf("AUDIO READBACK: %s LEVEL=%d mVpk MUTE=%d COMPONENTS=%d DEVIATION=%d Hz INPUT=%d dBFS ASQ=%02X ACOMP=%d GAIN=%d dB THRESHOLD=%d dBFS\n",a&&b&&c&&d&&e&&f&&g&&h?"OK":"INCOMPLETE",a?int(level&0x3FF):-1,b?int(mute):-1,c?int(components):-1,d?int(dev)*10:-1,e?inputDb:-127,e?asq:0,f?int(comp):-1,g?int(gain):-1,h?int(int16_t(threshold)):-127);}
void setAudioMode(uint8_t v){if(v>2)return;audioMode=v;if(eepromOK){prefs.putUChar("audioMode",v);prefs.putBool("micMode",v!=0);}if(online){applyInputLevel();audioDiag();}}
bool audio(bool enableRds=true){return prop(0x2100,(cfg.stereo?3:0)|(enableRds?4:0))&&prop(0x2105,cfg.muted?3:0);}
// Only change the text A/B flag for a different RadioText message. Keep it
// stable during preset, PS and PI edits. Disable only the RDS subcarrier
// during buffer replacement, never RF or the stereo pilot.
String loadedPS,loadedRT; uint16_t loadedPI=0; bool rdsLoaded=false;
bool loadRds(){
 if(!prop(0x2C01,cfg.pi))return false;
 char p[8];memset(p,' ',sizeof p);memcpy(p,cfg.ps,min(sizeof p,strlen(cfg.ps)));
 for(int i=0;i<2;i++)if(!cmd({0x36,uint8_t(i),uint8_t(p[4*i]),uint8_t(p[4*i+1]),uint8_t(p[4*i+2]),uint8_t(p[4*i+3])}))return false;
 char t[64];memset(t,' ',sizeof t);size_t len=min(sizeof t,strlen(cfg.rt));memcpy(t,cfg.rt,len);if(len<64)t[len]='\r';
 uint8_t nextAB=ab;if(!rdsLoaded||loadedRT!=cfg.rt)nextAB^=0x10;
 int groups=min(16,int((len+4)/4));uint8_t b[6]={};
 // Clear first, then fill the circular buffer while RDS is disabled.
 if(!cmd({0x35,2,0,0,0,0,0,0},b,6))return false;
 for(int i=0;i<groups;i++){
   if(!cmd({0x35,4,0x20,uint8_t(nextAB|i),uint8_t(t[i*4]),uint8_t(t[i*4+1]),uint8_t(t[i*4+2]),uint8_t(t[i*4+3])},b,6))return false;
 }
 if(!cmd({0x35,0,0,0,0,0,0,0},b,6))return false;
 Serial.printf("RDS groups=%d blocks=%u free=%u AB=%u\n",groups,b[3],b[2],nextAB?1:0);
 if(b[3]!=groups*3)return fail("RDS buffer block count");
 ab=nextAB;loadedPS=cfg.ps;loadedRT=cfg.rt;loadedPI=cfg.pi;rdsLoaded=true;return true;
}
bool rds(){
 if(!online)return false;
 if(rdsOK&&rdsLoaded&&loadedPI==cfg.pi&&loadedPS==cfg.ps&&loadedRT==cfg.rt)return true;
 optionalCommand=true;
 bool ok=audio(false)&&prop(0x2101,6625)&&prop(0x2103,200)&&prop(0x2C00,1)&&prop(0x2C02,3)&&prop(0x2C03,cfg.stereo?0x1008:0x0008)&&prop(0x2C04,3)&&prop(0x2C05,1)&&prop(0x2C06,0xE0E0)&&prop(0x2C07,0)&&loadRds();
 rdsOK=ok&&audio(true);if(!rdsOK)audio(false);optionalCommand=false;
 Serial.printf("RDS %s\n",rdsOK?"PROGRAMMED":"ERROR - RF retained");return rdsOK;
}
bool initTx(){online=false;txOn=false;rdsOK=false;rdsLoaded=false;actualPower=actualFreq=-1;digitalWrite(RST_PIN,LOW);vTaskDelay(pdMS_TO_TICKS(15));digitalWrite(RST_PIN,HIGH);vTaskDelay(pdMS_TO_TICKS(250));addr=0;for(uint8_t a:{0x63,0x11}){Wire.beginTransmission(a);if(!Wire.endTransmission()){addr=a;break;}}if(!addr)return fail("No I2C 0x63 / 0x11");uint8_t rev[9];if(!cmd({0x01,0x12,0x50},nullptr,0,1500)||!cmd({0x10,0},rev,9))return false;Serial.printf("SI4713 addr=0x%02X PN=%02X FW=%u.%u\n",addr,rev[1],rev[2],rev[3]);if(rev[1]!=13)return fail("Wrong chip ID");if(!prop(0x0201,32768)||!prop(0x2106,1)||!prop(0x2100,cfg.stereo?3:0)||!prop(0x2105,cfg.muted?3:0))return false;online=true;err="READY";applyInputLevel();if(wantTX){if(!tune()||!setPower(cfg.power))return false;}else if(!setPower(0))return false;rds();audioDiag();return online;}
void updateFreq(int f){int next=constrain(f,1750,2160);if(next==cfg.freq)return;cfg.freq=next;cfg.active=-1;queueSave();if(online&&wantTX&&tune()&&actualPower!=cfg.power)setPower(cfg.power);}
void updatePower(int p){int next=constrain(p,88,115);if(next==cfg.power)return;cfg.power=next;syncActivePower();queueSave();Serial.printf("PWR SET=%d dBuV; RF=%d; TX request=%d\n",cfg.power,actualPower,wantTX);if(online&&wantTX&&actualPower!=cfg.power)setPower(cfg.power);}
void requestTX(bool on){wantTX=on;Serial.printf("TX request %s\n",on?"ON":"OFF");if(!online){if(on)initTx();else digitalWrite(RST_PIN,LOW);return;}if(on){if(actualFreq!=cfg.freq*5&&!tune())return;if(actualPower!=cfg.power)setPower(cfg.power);}else if(txOn||actualPower<0)setPower(0);else Serial.println("RF already OFF");}
void toggleTX(){requestTX(!txOn);}
void field(int x,int y,int w,int h,const String &v,uint16_t color,int font){lcd.fillRect(x,y,w,h,BG);lcd.setTextColor(color,BG);lcd.setTextPadding(0);lcd.drawCentreString(v,x+w/2,y+(h-lcd.fontHeight(font))/2,font);}
bool waterfall=false; int edit=0;
constexpr int BAT_PIN=34, USB_PIN=22;
// Battery-equipped CYD: onboard 1:1 divider on GPIO34. Standard CYD: LDR instead.
static bool powerSense=true,usbSense=false; // USB input requires separate verified wiring
static int batteryMv=-1;static bool usbPresent=false;
static uint32_t powerAt=0;static int powerDrawMv=-999;static int powerDrawUSB=-1;
static bool powerDrawEnabled=false;
// Approximate five-segment state indicator for a single Li-ion cell.
int batterySegments(int mv){return mv<0?0:constrain(((mv-3000)*5+1199)/1200,0,5);}
void drawPower(bool force=false){
  if(!force&&powerDrawMv==batteryMv&&powerDrawUSB==(usbSense?int(usbPresent):-1)&&powerDrawEnabled==powerSense)return;
  powerDrawMv=batteryMv;powerDrawUSB=usbSense?int(usbPresent):-1;powerDrawEnabled=powerSense;
  lcd.fillRect(237,0,83,26,BG);
  lcd.drawRect(240,1,74,17,TFT_WHITE);lcd.fillRect(314,6,4,7,TFT_WHITE);
  bool valid=powerSense&&batteryMv>=0;int n=valid?batterySegments(batteryMv):0;
  uint16_t color=batteryMv<3400?TFT_RED:batteryMv<3650?TFT_YELLOW:TFT_GREEN;
  // Voltage is inside the battery outline, above its five separate segments.
  for(int i=0;i<5;i++)lcd.fillRect(243+i*14,12,12,4,i<n?color:PANEL);
  char b[16];if(valid)snprintf(b,sizeof b,"%.2fV",batteryMv/1000.0f);else snprintf(b,sizeof b,"--.--V");
  lcd.setTextPadding(0);lcd.setTextColor(TFT_WHITE,BG);lcd.drawCentreString(b,277,3,1);
  lcd.setTextColor(usbSense&&usbPresent?TFT_GREEN:TFT_LIGHTGREY,BG);
  lcd.drawString("V7",240,18,1);
  lcd.drawRightString(!usbSense?"USB N/A":usbPresent?"USB ON":"USB OFF",318,18,1);
}


String oldHead,oldText,oldF,oldStatus,oldInfo,oldList,oldTx,oldExtra,scrollSource; uint32_t scrollAt=0; unsigned scrollPos=0;
void draw(){if(settings||calibrating||lcdTest||waterfall)return;String head=String(cfg.ps)+" / RDS TX";String msg=cfg.rt;
 if(msg!=scrollSource){scrollSource=msg;scrollPos=0;scrollAt=millis();}
 if(textWidth2(msg)>298){if(millis()-scrollAt>=330){scrollAt=millis();scrollPos=(scrollPos+1)%(msg.length()+5);}String wrap=msg+"     "+msg;msg=wrap.substring(scrollPos);while(msg.length()&&textWidth2(msg)>298)msg.remove(msg.length()-1);}else scrollPos=0;
 if(head!=oldHead||msg!=oldText){lcd.fillRect(6,28,308,34,DARK);lcd.setTextColor(GREEN,DARK);lcd.drawString(head,10,29,2);lcd.setTextColor(TFT_WHITE,DARK);lcd.drawString(msg,10,46,2);oldHead=head;oldText=msg;}

 String f=freqText(cfg.freq)+" MHz",st=online?(txOn?"TRANSMITTING":"TX OFF / READY"):err,info=String("SET ")+String(cfg.power)+" / RF "+(online?String(actualPower):String("?"));if(f!=oldF){field(4,71,180,34,f,GREEN,4);oldF=f;}if(st!=oldStatus){field(4,106,180,19,st,online?TFT_WHITE:TFT_RED,2);oldStatus=st;}if(info!=oldInfo){field(4,126,180,19,info,TFT_WHITE,2);oldInfo=info;}String extra=String(rdsOK?"RDS ":"RDS! ")+(cfg.stereo?"ST":"MONO")+(cfg.muted?" MUTE":"")+(cfg.power==88?" | MIN":cfg.power==115?" | MAX":"");if(extra!=oldExtra){field(4,146,180,15,extra,TFT_LIGHTGREY,1);oldExtra=extra;}
 String key=String(cfg.count)+":"+String(listTop)+":"+String(selected)+":"+f;for(int i=listTop;i<cfg.count&&i<listTop+5;i++)key+=String(cfg.list[i].name)+String(cfg.list[i].frequency)+String(cfg.list[i].power);if(key!=oldList){oldList=key;lcd.fillRect(191,86,125,101,DARK);for(int i=listTop;i<cfg.count&&i<listTop+5;i++){int y=87+20*(i-listTop);auto &s=cfg.list[i];uint16_t bg=i==selected?0x34AC:DARK;lcd.fillRect(192,y,123,19,bg);lcd.setTextColor(TFT_WHITE,bg);lcd.drawString(s.name,195,y+5,1);lcd.drawRightString(freqText(s.frequency),312,y+3,2);}if(!cfg.count){lcd.setTextColor(TFT_LIGHTGREY,DARK);lcd.drawCentreString("Press ADD",253,122,2);}}
 String tx=txOn?"TX OFF":"TX ON";if(tx!=oldTx){button(65,204,58,34,tx.c_str());oldTx=tx;}}
void layout(){waterfall=false;settings=false;lcdTest=false;lcd.fillScreen(BG);button(4,2,66,23,"FFT/WF");button(72,2,68,23,"EDIT RDS");button(145,2,87,23,"SETTINGS");drawPower(true);lcd.drawRect(4,26,312,38,BORDER);lcd.drawFastVLine(187,68,168,BORDER);lcd.drawRect(190,85,127,103,BORDER);lcd.drawString("PRESETS  | NEW",192,70,1);button(4,165,43,34,"-0.5");button(49,165,43,34,"-.05");button(94,165,43,34,"+.05");button(139,165,45,34,"+0.5");button(4,204,58,34,"PWR -");button(126,204,58,34,"PWR +");button(191,190,61,22,"UP");button(254,190,62,22,"DOWN");button(191,214,61,24,"ADD");button(254,214,62,24,"DEL");oldHead=oldText=oldF=oldStatus=oldInfo=oldList=oldTx=oldExtra="";draw();}
void showSettings(){settings=true;lcd.fillScreen(BG);textField(0,30,"SETTINGS - SI4713",TFT_CYAN,2);button(8,32,304,35,"TOUCH CALIBRATION");button(8,72,304,35,"ROTATE DISPLAY 180");button(8,112,150,35,cfg.stereo?"STEREO":"MONO");button(162,112,150,35,cfg.muted?"UNMUTE":"MUTE");button(8,152,150,35,"RECONNECT");button(162,152,150,35,audioModeLabel());button(8,197,304,38,"BACK TO TX");}
void target(){
  lcd.fillScreen(BG);lcd.setTextColor(TFT_WHITE,BG);lcd.setTextPadding(0);
  lcd.drawCentreString("TX V7 TOUCH CALIBRATION",160,65,2);
  lcd.drawCentreString("Hold target, then release",160,84,2);
  lcd.drawCentreString(String(cp+1)+" / 5",160,155,2);
  int x=tx[cp],y=ty[cp];lcd.drawCircle(x,y,12,TFT_YELLOW);lcd.drawFastHLine(x-16,y,33,TFT_YELLOW);lcd.drawFastVLine(x,y-16,33,TFT_YELLOW);
}
void beginCal(bool back=false){returnToSettings=back;calibrating=true;cp=0;calDown=false;waitRelease=true;releaseAt=0;samples=0;held=false;pointAt=millis();target();}
bool solveCal(){
  float mx=0,my=0,px=0,py=0;for(int i=0;i<5;i++){mx+=rx[i];my+=ry[i];px+=tx[i];py+=ty[i];}mx/=5;my/=5;px/=5;py/=5;
  float xx=0,xy=0,yy=0,xt=0,yt=0,xu=0,yu=0;
  for(int i=0;i<5;i++){float x=rx[i]-mx,y=ry[i]-my,t=tx[i]-px,u=ty[i]-py;xx+=x*x;xy+=x*y;yy+=y*y;xt+=x*t;yt+=y*t;xu+=x*u;yu+=y*u;}
  float det=xx*yy-xy*xy;if(det<1e8f)return false;
  Cal candidate{};
  candidate.ax=(xt*yy-yt*xy)/det;candidate.bx=(yt*xx-xt*xy)/det;candidate.cx=px-candidate.ax*mx-candidate.bx*my;
  candidate.ay=(xu*yy-yu*xy)/det;candidate.by=(yu*xx-xu*xy)/det;candidate.cy=py-candidate.ay*mx-candidate.by*my;
  float err=0;for(int i=0;i<5;i++){float dx=candidate.ax*rx[i]+candidate.bx*ry[i]+candidate.cx-tx[i],dy=candidate.ay*rx[i]+candidate.by*ry[i]+candidate.cy-ty[i];err+=dx*dx+dy*dy;}
  Serial.printf("CAL RMS %.1f px\n",sqrtf(err/5));
  if(!validCal(candidate)||err/5>900)return false;
  cal=candidate;
  return true;
}
void finishCal(bool ok){
  calibrating=false;held=false;
  if(ok){calValid=true;saveConfig();Serial.println("CAL OK - saved");}
  else Serial.println("CAL CANCELLED - use UART c to retry");
  if(returnToSettings)showSettings();else layout();
}
void changeDisplay(){
  if(calibrating){finishCal(false);}
  rotation^=2;lcd.setRotation(rotation);lcd.setTextPadding(0);
  if(calValid){cal.ax=-cal.ax;cal.bx=-cal.bx;cal.cx=319-cal.cx;cal.ay=-cal.ay;cal.by=-cal.by;cal.cy=239-cal.cy;}
  saveConfig();Serial.printf("ROTATE: %d LCD=%dx%d\n",rotation,lcd.width(),lcd.height());if(lcdTest)drawLcdTest();else if(settings)showSettings();else layout();
}
void calibrationPoll(uint32_t now){
  if(now-calPollAt<20)return;calPollAt=now;
  if(now-pointAt>30000){finishCal(false);return;}
  TS_Point p=touch.getPoint();
  bool pressed=p.z>=300 && p.x>20 && p.x<4075 && p.y>20 && p.y<4075;
  if(waitRelease){
    if(pressed)releaseAt=0;
    else {if(!releaseAt)releaseAt=now;if(now-releaseAt>=100){waitRelease=false;releaseAt=0;}}
    return;
  }
  if(pressed){
    releaseAt=0;
    if(!calDown){calDown=true;calStart=now;samples=0;sumX=sumY=0;}
    if(now-calStart>=60 && samples<12){
      sumX+=p.x;sumY+=p.y;samples++;
      if(samples==3){lcd.fillRect(0,104,320,22,BG);lcd.setTextColor(TFT_GREEN,BG);lcd.drawCentreString("Release now",160,105,2);}
    }
    return;
  }
  if(!calDown)return;
  if(!releaseAt){releaseAt=now;return;}
  if(now-releaseAt<100)return;
  calDown=false;releaseAt=0;
  if(samples<3){lcd.fillRect(0,104,320,22,BG);lcd.setTextColor(TFT_WHITE,BG);lcd.drawCentreString("Hold for 1 second",160,105,2);return;}
  rx[cp]=sumX/samples;ry[cp]=sumY/samples;
  Serial.printf("CAL %d/5 raw %.0f %.0f\n",cp+1,rx[cp],ry[cp]);
  if(++cp<5){pointAt=now;target();return;}
  if(solveCal()){finishCal(true);return;}
  // No endless auto-restart: preserve previous valid calibration, allow manual retry.
  Serial.println("CAL FAILED - press c to retry");finishCal(false);
}
void drawLcdTest(){
  int w=lcd.width(),h=lcd.height();
  lcd.fillScreen(TFT_BLACK);lcd.setTextPadding(0);lcd.setTextColor(TFT_WHITE,TFT_BLACK);
  lcd.drawRect(0,0,w,h,TFT_WHITE);lcd.drawRect(3,3,w-6,h-6,TFT_GREEN);
  lcd.fillRect(8,8,24,24,TFT_RED);lcd.fillRect(w-32,8,24,24,TFT_GREEN);
  lcd.fillRect(8,h-32,24,24,TFT_CYAN);lcd.fillRect(w-32,h-32,24,24,TFT_YELLOW);
  lcd.drawString("TL",36,10,2);lcd.drawRightString("TR",w-36,10,2);
  lcd.drawString("BL",36,h-29,2);lcd.drawRightString("BR",w-36,h-29,2);
  lcd.drawCentreString("TOP",w/2,8,2);lcd.drawCentreString("BOTTOM",w/2,h-23,2);
  lcd.drawFastHLine(10,h/2,w-20,TFT_WHITE);lcd.drawFastVLine(w/2,32,h-64,TFT_WHITE);
  lcd.fillRect(w/2-95,h/2-35,190,70,TFT_BLACK);
  lcd.drawCentreString("USB LEFT <--",w/2,h/2-30,2);
  lcd.drawCentreString(String(w)+" x "+String(h)+" ROT "+String(rotation),w/2,h/2-8,2);
  lcd.drawCentreString("UART: r=flip, b=back",w/2,h/2+14,2);
  Serial.printf("LCD TEST rotation=%d %dx%d; verify all 4 corners and USB LEFT arrow\n",rotation,w,h);
}
// QWERTY editor: all coordinates shared by rendering and touch hit testing.
String draft,editPS,editRT; bool lower=false,symbols=false;
unsigned caret=0,viewStart=0; int caretX=5; bool caretVisible=true; uint32_t caretAt=0;
enum KeyId { K_NONE=0, K_SHIFT=256,K_DEL,K_LEFT,K_RIGHT,K_SYMBOLS,K_FIELD,K_SAVE,K_BACK };
struct Key {int x,y,w,h,id;};
Key keyMap[48]; int keyCount=0;
void addKey(int x,int y,int w,int h,int id){if(keyCount<48)keyMap[keyCount++]={x,y,w,h,id};}
void buildKeys(){keyCount=0;
 const char* nums=symbols?"!@#$%^&*()":"1234567890";
 const char* q=symbols?"-_+=[]{}\\|":"QWERTYUIOP";
 const char* a=symbols?";:'\"<>?,.":"ASDFGHJKL";
 const char* z=symbols?"/`~":"ZXCVBNM";
 for(int i=0;i<10;i++)addKey(2+i*32,74,30,26,nums[i]);
 for(int i=0;i<10;i++)addKey(2+i*32,102,30,26,q[i]);
 for(int i=0;i<9;i++)addKey(18+i*32,130,30,26,a[i]);
 addKey(2,158,41,26,symbols?K_SYMBOLS:K_SHIFT);
 if(symbols){for(int i=0;i<3;i++)addKey(78+i*54,158,50,26,z[i]);}
 else{for(int i=0;i<7;i++)addKey(45+i*31,158,29,26,z[i]);}
 addKey(262,158,56,26,K_DEL);
 addKey(2,186,28,26,K_LEFT);addKey(32,186,28,26,K_RIGHT);addKey(62,186,26,26,'-');addKey(90,186,140,26,' ');addKey(232,186,25,26,'.');addKey(259,186,25,26,',');addKey(286,186,32,26,K_SYMBOLS);
 addKey(2,214,104,25,K_FIELD);addKey(108,214,104,25,K_SAVE);addKey(214,214,104,25,K_BACK);
}
String keyLabel(int id){switch(id){case K_SHIFT:return lower?"ABC":"abc";case K_DEL:return "DEL";case K_LEFT:return "<";case K_RIGHT:return ">";case K_SYMBOLS:return symbols?"ABC":"SYM";case K_FIELD:return edit==1?"MESSAGE >":"< NAME";case K_SAVE:return "SAVE";case K_BACK:return "BACK";case ' ':return "SPACE";default:char c=char(id);if(lower&&c>='A'&&c<='Z')c+=32;return String(c);}}
void drawKeys(){buildKeys();lcd.startWrite();lcd.fillRect(0,74,320,166,BG);for(int i=0;i<keyCount;i++){const Key &k=keyMap[i];uint16_t color=k.id==K_SAVE?0x2408:k.id==K_DEL?0x7800:k.id==K_BACK?0x39E7:k.id==K_SHIFT||k.id==K_FIELD||k.id==K_SYMBOLS?0x03EF:0x39C7;
 lcd.fillRoundRect(k.x,k.y,k.w,k.h,4,color);lcd.drawRoundRect(k.x,k.y,k.w,k.h,4,0xA534);lcd.setTextColor(TFT_WHITE,color);lcd.setTextPadding(0);String label=keyLabel(k.id);int font=(k.id<256&&k.id!=' '&&!symbols)?4:2;lcd.drawCentreString(label,k.x+k.w/2,k.y+(k.h-lcd.fontHeight(font))/2,font);
 }lcd.endWrite();}
int hitKey(int x,int y){for(int i=0;i<keyCount;i++){const Key &k=keyMap[i];if(x>=k.x&&x<k.x+k.w&&y>=k.y&&y<k.y+k.h)return k.id;}return K_NONE;}
unsigned editLimit(){return edit==1?8:64;}
void paintCaret(bool on){lcd.fillRect(caretX,29,2,17,on?TFT_WHITE:DARK);}
void editText(){caret=min(caret,(unsigned)draft.length());viewStart=min(viewStart,caret);while(viewStart<caret&&textWidth2(draft.substring(viewStart,caret))>300)viewStart++;
 String visible=draft.substring(viewStart);while(visible.length()&&textWidth2(visible)>306)visible.remove(visible.length()-1);
 lcd.fillRect(2,24,316,47,DARK);lcd.drawRect(2,24,316,47,BORDER);lcd.setTextColor(TFT_WHITE,DARK);lcd.setTextPadding(0);lcd.drawString(visible,6,29,2);
 caretX=min(310,6+(int)textWidth2(draft.substring(viewStart,caret))); // two-pixel caret in gap; redraw text when hiding to preserve glyph
 lcd.setTextColor(TFT_LIGHTGREY,DARK);lcd.drawString(String(caret)+" / "+String(draft.length())+"     MAX "+String(editLimit()),6,51,1);caretVisible=true;caretAt=millis();paintCaret(true);
}
void cursorPoll(uint32_t now){if(now-caretAt<500)return;caretAt=now;if(caretVisible){ // redraw only the text line, never the keyboard
 lcd.fillRect(5,27,310,21,DARK);lcd.setTextColor(TFT_WHITE,DARK);String v=draft.substring(viewStart);while(v.length()&&textWidth2(v)>306)v.remove(v.length()-1);lcd.drawString(v,6,29,2);caretVisible=false;
 }else{paintCaret(true);caretVisible=true;}}
void editUI(){lcd.fillScreen(BG);textField(0,23,edit==1?"RDS STATION NAME (PS)":"RDS MESSAGE (RadioText)",GREEN,2);editText();drawKeys();}
void openEditor(){edit=1;editPS=cfg.ps;editRT=cfg.rt;draft=editPS;caret=draft.length();viewStart=0;lower=false;symbols=false;editUI();}
void editInsert(int id){if(id==K_DEL){if(caret){draft.remove(caret-1,1);--caret;}else return;}else if(id==K_LEFT){if(caret)--caret;else return;}else if(id==K_RIGHT){if(caret<draft.length())++caret;else return;}else if(id>0&&id<128&&draft.length()<editLimit()){char c=char(id);if(lower&&c>='A'&&c<='Z')c+=32;draft=draft.substring(0,caret)+String(c)+draft.substring(caret);++caret;}else return;editText();}
void copyText(char *dst,size_t n,const String &s){size_t len=min(n-1,(size_t)s.length());for(size_t i=0;i<len;i++)dst[i]=(s[i]>=32&&s[i]<=126)?s[i]:' ';dst[len]=0;}
constexpr int FN=1024,WW=300,WH=104; static float re[FN],im[FN];static uint16_t adcBuf[FN],history[WW*WH];static int adcFill=0;static bool adcRunning=false;static float fs=48000;static uint32_t wfAt=0;
uint32_t touchGuardUntil=0;
void stopWaterfall(){Serial.printf("WF EXIT SET=%d RF=%d TX=%d\n",cfg.power,actualPower,wantTX);if(pendingSave)saveConfig();if(adcRunning){i2s_adc_disable(I2S_NUM_0);i2s_driver_uninstall(I2S_NUM_0);adcRunning=false;}waterfall=false;layout();touchGuardUntil=millis()+250;}
void startWaterfall(){Serial.printf("WF ENTER SET=%d RF=%d TX=%d\n",cfg.power,actualPower,wantTX);if(pendingSave)saveConfig();waterfall=true;adcFill=0;memset(history,0,sizeof history);lcd.fillScreen(BG);button(4,217,312,22,"BACK TO TX");lcd.setTextColor(TFT_WHITE,BG);lcd.drawString("GPIO35 MIC FFT / WATERFALL",4,3,2);lcd.drawString("0 Hz              10 kHz             20 kHz",10,204,1);i2s_config_t c={};c.mode=(i2s_mode_t)(I2S_MODE_MASTER|I2S_MODE_RX|I2S_MODE_ADC_BUILT_IN);c.sample_rate=48000;c.bits_per_sample=I2S_BITS_PER_SAMPLE_16BIT;c.channel_format=I2S_CHANNEL_FMT_ONLY_RIGHT;c.communication_format=I2S_COMM_FORMAT_STAND_I2S;c.dma_buf_count=8;c.dma_buf_len=256;esp_err_t e=i2s_driver_install(I2S_NUM_0,&c,0,nullptr);if(e==ESP_OK){e=i2s_set_adc_mode(ADC_UNIT_1,ADC1_CHANNEL_7);if(e==ESP_OK)e=adc1_config_channel_atten(ADC1_CHANNEL_7,ADC_ATTEN_DB_11);if(e==ESP_OK)e=i2s_adc_enable(I2S_NUM_0);if(e!=ESP_OK)i2s_driver_uninstall(I2S_NUM_0);}adcRunning=e==ESP_OK;if(!adcRunning){lcd.drawString("ADC DMA ERROR",10,40,2);return;}fs=i2s_get_clk(I2S_NUM_0);if(fs<1000)fs=48000;}
uint16_t heat(float t){t=constrain(t,0.0f,1.0f);int r=constrain(int((t-.5f)*62),0,31),g=constrain(int((t-.25f)*84),0,63),b=constrain(int(t*124),0,31);return (r<<11)|(g<<5)|b;}
void waterfallPoll(){if(!waterfall||!adcRunning)return;size_t n=0;i2s_read(I2S_NUM_0,adcBuf+adcFill,(FN-adcFill)*2,&n,0);adcFill+=n/2;if(adcFill<FN)return;adcFill=0;if(millis()-wfAt<85)return;wfAt=millis();float mean=0;for(int i=0;i<FN;i++)mean+=adcBuf[i]&4095;mean/=FN;for(int i=0;i<FN;i++){re[i]=((adcBuf[i]&4095)-mean)*(.5f-.5f*cosf(6.2831853f*i/(FN-1)));im[i]=0;}for(int i=1,j=0;i<FN;i++){int bit=FN>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j){float t=re[i];re[i]=re[j];re[j]=t;}}for(int len=2;len<=FN;len*=2){for(int j=0;j<len/2;j++){float a=-6.2831853f*j/len,wr=cosf(a),wi=sinf(a);for(int i=j;i<FN;i+=len){int b=i+len/2;float tr=wr*re[b]-wi*im[b],ti=wr*im[b]+wi*re[b];re[b]=re[i]-tr;im[b]=im[i]-ti;re[i]+=tr;im[i]+=ti;}}}int peak=1;for(int i=2;i<min(FN/2,int(20000*FN/fs));i++)if(re[i]*re[i]+im[i]*im[i]>re[peak]*re[peak]+im[peak]*im[peak])peak=i;memmove(history+WW,history,WW*(WH-1)*2);lcd.fillRect(0,20,320,16,BG);lcd.setTextColor(GREEN,BG);lcd.drawString(String("Peak ")+String(peak*fs/FN,0)+" Hz",8,20,2);lcd.startWrite();for(int x=0;x<WW;x++){int k=constrain(int((x+.5f)*20000*FN/(WW*fs)),1,FN/2-1);float db=20*log10f(max(4*sqrtf(re[k]*re[k]+im[k]*im[k])/(FN*2048),1e-6f));float t=constrain((db+90)/70,0.0f,1.0f);history[x]=heat(t);int h=int(60*t);lcd.drawFastVLine(10+x,38,60-h,BG);if(h)lcd.drawFastVLine(10+x,98-h,h,GREEN);}lcd.pushImage(10,100,WW,WH,history);lcd.endWrite();}
void powerPoll(){uint32_t now=millis();if(now-powerAt<1000)return;powerAt=now;usbPresent=usbSense&&digitalRead(USB_PIN);if(powerSense&&!adcRunning){uint32_t sum=0;for(int i=0;i<16;i++)sum+=analogReadMilliVolts(BAT_PIN);int mv=sum/8;batteryMv=(mv>=2400&&mv<=4400)?((mv+5)/10)*10:-1;}else if(!powerSense)batteryMv=-1;if(!waterfall&&!edit&&!settings&&!calibrating&&!lcdTest)drawPower();}
int lastPresetTap=-1;uint32_t lastPresetAt=0;
void storePreset(int i){auto &p=cfg.list[i];p.frequency=cfg.freq;memcpy(p.name,cfg.ps,9);memcpy(p.rt,cfg.rt,65);p.pi=cfg.pi;p.power=cfg.power;p.stereo=cfg.stereo;p.muted=cfg.muted;cfg.active=i;saveConfig();}
void recallPreset(int i){const auto &p=cfg.list[i];cfg.freq=p.frequency;cfg.power=p.power;memcpy(cfg.ps,p.name,9);memcpy(cfg.rt,p.rt,65);cfg.pi=p.pi;cfg.stereo=p.stereo;cfg.muted=p.muted;cfg.active=i;saveConfig();if(online){if(wantTX){if(actualFreq!=cfg.freq*5&&!tune())return;if(actualPower!=cfg.power&&!setPower(cfg.power))return;}rdsOK=false;rds();}Serial.printf("PRESET %d SET=%d TX=%d\n",i+1,cfg.power,wantTX);}
void touchAction(int x,int y){if(!waterfall&&!edit&&!settings&&!(x>=187&&y>=87&&y<187))lastPresetTap=-1;if(waterfall){if(y>=217)stopWaterfall();return;}if(edit){int k=hitKey(x,y);if(k==K_SHIFT){lower=!lower;drawKeys();}else if(k==K_SYMBOLS){symbols=!symbols;drawKeys();}else if(k==K_FIELD){if(edit==1){editPS=draft;edit=2;draft=editRT;}else{editRT=draft;edit=1;draft=editPS;}caret=draft.length();viewStart=0;editUI();}else if(k==K_SAVE){if(edit==1)editPS=draft;else editRT=draft;copyText(cfg.ps,9,editPS);copyText(cfg.rt,65,editRT);queueSave();if(online)rds();edit=0;layout();}else if(k==K_BACK){edit=0;layout();}else editInsert(k);return;}

 if(settings){if(y>=32&&y<67)beginCal(true);else if(y>=72&&y<107)changeDisplay();else if(y>=112&&y<147){if(x<160)cfg.stereo=!cfg.stereo;else cfg.muted=!cfg.muted;syncActivePower();if(online){optionalCommand=true;audio(rdsOK);if(rdsOK)prop(0x2C03,cfg.stereo?0x1008:0x0008);optionalCommand=false;}queueSave();showSettings();}else if(y>=152&&y<187){if(x<160)initTx();else setAudioMode((audioMode+1)%3);showSettings();}else if(y>=197)layout();return;}
 if(y<26){if(x<70){startWaterfall();}else if(x<140){openEditor();}else if(x<234)showSettings();return;}
 if(x<187){if(y>=165&&y<199)updateFreq(cfg.freq+(x<49?-10:x<94?-1:x<139?1:10));else if(y>=204){if(x<65)updatePower(cfg.power-1);else if(x<126)toggleTX();else updatePower(cfg.power+1);}return;}
 if(y>=68&&y<85){selected=-1;lastPresetTap=-1;return;}
 if(y>=87&&y<187){int i=listTop+(y-87)/20;if(i>=0&&i<cfg.count){uint32_t now=millis();if(i==selected&&i==lastPresetTap&&now-lastPresetAt<=550){lastPresetTap=-1;recallPreset(i);}else{selected=i;lastPresetTap=i;lastPresetAt=now;}}else{selected=-1;lastPresetTap=-1;}}
 else if(y>=190&&y<213){lastPresetTap=-1;listTop=constrain(listTop+(x<254?-1:1),0,max(0,int(cfg.count)-5));}
 else if(y>=214){lastPresetTap=-1;if(x<254){if(selected>=0&&selected<cfg.count)storePreset(selected);else if(cfg.count<24){selected=cfg.count++;storePreset(selected);listTop=max(0,int(cfg.count)-5);}}
 else if(selected>=0&&selected<cfg.count){if(cfg.active==selected)cfg.active=-1;else if(cfg.active>selected)--cfg.active;for(int i=selected;i+1<cfg.count;i++)cfg.list[i]=cfg.list[i+1];--cfg.count;selected=-1;listTop=min(listTop,max(0,int(cfg.count)-5));saveConfig();}}}

void serialCmd(String s){s.trim();if(!s.length())return;if(s=="c"){if(waterfall)stopWaterfall();edit=0;lcdTest=false;beginCal(settings);}else if(s=="r"){if(waterfall)stopWaterfall();edit=0;changeDisplay();}else if(s=="x"&&calibrating)finishCal(false);else if(s=="l"){if(waterfall)stopWaterfall();lcdTest=true;drawLcdTest();}else if(s=="b"){if(waterfall)stopWaterfall();edit=0;layout();}else if(s=="!on"){requestTX(true);}else if(s=="!off"){requestTX(false);}else if(s=="!retry")initTx();else if(s=="!mic"){setAudioMode(1);if(settings)showSettings();}else if(s=="!line"){setAudioMode(0);if(settings)showSettings();}else if(s=="!micmax"){setAudioMode(2);if(settings)showSettings();}else if(s=="!audio"){audioDiag();}else if(s=="!status"){if(online)readTune();}else if(s=="U"){usbSense=!usbSense;prefs.putBool("usb",usbSense);if(usbSense)pinMode(USB_PIN,INPUT);powerAt=0;}else if(s=="B"){powerSense=!powerSense;prefs.putBool("bat",powerSense);powerAt=0;}else if(s=="+")updateFreq(cfg.freq+1);else if(s=="-")updateFreq(cfg.freq-1);else if(s.startsWith("!freq ")){float f=s.substring(6).toFloat();if(f>=87.5&&f<=108)updateFreq(lroundf(f*20));}else if(s.startsWith("!power ")){int p=s.substring(7).toInt();if(p>=88&&p<=115)updatePower(p);}else if(s.startsWith("!ps ")){copyText(cfg.ps,9,s.substring(4));if(online)rds();queueSave();}else if(s.startsWith("!rt ")){copyText(cfg.rt,65,s.substring(4));if(online)rds();queueSave();}else if(s.startsWith("!pi ")){unsigned long p=strtoul(s.c_str()+4,nullptr,16);if(p>0&&p<=65535){cfg.pi=p;if(online)rds();queueSave();}}else Serial.println("c r x l b + - | !on !off !retry !freq 106.25 !power 88 !ps CYD FM !rt Hello !pi 1234 | !mic !line !micmax !audio");}
void setup(){Serial.begin(115200);Serial.println("CYD FM TX V7 - SI4713 - GPIO19/18/23");loadConfig();audioMode=eepromOK?prefs.getUChar("audioMode",prefs.getBool("micMode",true)?1:0):1;if(audioMode>2)audioMode=1;usbSense=prefs.getBool("usb",false);powerSense=prefs.getBool("bat",true);if(usbSense)pinMode(USB_PIN,INPUT);pinMode(5,OUTPUT);digitalWrite(5,HIGH);pinMode(21,OUTPUT);digitalWrite(21,HIGH);pinMode(15,OUTPUT);digitalWrite(15,HIGH);pinMode(33,OUTPUT);digitalWrite(33,HIGH);touchBus.begin(25,39,32,33);touch.begin(touchBus);touch.setRotation(0);lcd.init();
#ifdef CYD_LGFX
 lcd.setColorDepth(16);lcd.initDMA();
#endif
 lcd.setRotation(rotation);lcd.setTextPadding(0);pinMode(RST_PIN,OUTPUT);digitalWrite(RST_PIN,LOW);Wire.begin(SDA_PIN,SCL_PIN,100000);Wire.setTimeOut(30);initTx();if(calValid)layout();else beginCal();serialCmd("help");}
// One immediate action for repeatable keys, then 500 ms, 500 ms, 180 ms, 90 ms, 65 ms.
int repeatKey(int x,int y){if(edit){int k=hitKey(x,y);return ((k>0&&k<128)||k==K_DEL||k==K_LEFT||k==K_RIGHT)?1000+k:0;}
 if(settings||waterfall||calibrating||lcdTest)return 0;
 if(x<187&&y>=165&&y<199)return 1+(x<49?0:x<94?1:x<139?2:3);
 if(x<187&&y>=204)return x<65?5:x>=126?6:0;
 if(x>=187&&y>=190&&y<213)return x<254?7:8;
 return 0;}
void touchPoll(uint32_t now){static int x=0,y=0,repeat=0;static bool cancelled=false;static uint32_t releasedAt=0,touchAt=0,repeatAt=0,pressedAt=0;
 if(now-touchAt<12)return;touchAt=now;
 if(touchGuardUntil){if(touch.touched()){touchGuardUntil=millis()+250;return;}if((int32_t)(now-touchGuardUntil)<0)return;touchGuardUntil=0;}
 TS_Point p{};bool down=touch.touched();if(down){p=touch.getPoint();down=p.z>=300;}if(down){releasedAt=0;int px=constrain(int(lroundf(cal.ax*p.x+cal.bx*p.y+cal.cx)),0,319),py=constrain(int(lroundf(cal.ay*p.x+cal.by*p.y+cal.cy)),0,239);
 if(!held){held=true;cancelled=false;x=px;y=py;pressedAt=now;repeat=repeatKey(x,y);repeatAt=now+500;if(repeat)touchAction(x,y);}
 else if(repeat&&!cancelled){if(repeatKey(x,y)!=repeat){cancelled=true;return;}if(repeatKey(px,py)!=repeat){if(abs(px-x)>14||abs(py-y)>14){cancelled=true;return;}}if((int32_t)(now-repeatAt)>=0){deferRepeatSave=true;touchAction(x,y);deferRepeatSave=false;uint32_t duration=now-pressedAt;uint32_t interval=duration<1000?500:duration<1800?180:duration<3000?90:65;repeatAt=millis()+interval;}}
 }else if(held){if(!releasedAt)releasedAt=now;if(now-releasedAt>=45){held=false;releasedAt=0;if(!repeat&&!cancelled)touchAction(x,y);if(pendingSave)saveConfig();repeat=0;cancelled=false;}}
}
void loop(){uint32_t now=millis();static String line;while(Serial.available()){char c=Serial.read();if(c=='\n'||c=='\r'){serialCmd(line);line="";}else if(line.length()<120)line+=c;else line="";}if(pendingSave&&now-saveAt>=2000&&!calibrating)saveConfig();static uint32_t diag=0;if(now-diag>=2000){diag=now;if(online){uint8_t b[5];optionalCommand=true;if(cmd({0x34,1},b,5)){asq=b[1];inputDb=(int8_t)b[4];}bool good=readTune();optionalCommand=false;if(!good){fail("RF status communication lost");}else if(wantTX&&(!txOn||actualPower!=cfg.power||actualFreq!=cfg.freq*5)){Serial.println("RF setpoint mismatch; restoring requested settings");if(actualFreq==cfg.freq*5||tune())setPower(cfg.power);}else if(!wantTX&&txOn){Serial.println("Unexpected RF ON; disabling power");setPower(0);}}Serial.printf("SI4713 I2C=%d TX=%d F=%s PWR_SET=%d dBuV RF=%d dBuV ASQ=%02X INPUT=%d dBFS PS='%s' RT='%s'\n",online,txOn,freqText(cfg.freq).c_str(),cfg.power,actualPower,asq,inputDb,cfg.ps,cfg.rt);}static uint32_t retryAt=0;if(wantTX&&!online&&now-retryAt>=5000){retryAt=now;initTx();}static uint32_t rdsRetryAt=0;if(online&&!rdsOK&&!edit&&now-rdsRetryAt>=8000){rdsRetryAt=now;rds();}powerPoll();if(calibrating){calibrationPoll(now);return;}if(lcdTest||!calValid)return;touchPoll(now);if(waterfall)waterfallPoll();else if(edit)cursorPoll(millis());else draw();}
