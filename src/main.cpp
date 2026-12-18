#include <Arduino.h>
#include <DHT.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>
#include "secrets.h"
DHT dht(27,DHT22);
constexpr int MQ135=34,MQ3=35,GREEN=18,YELLOW=19,RED=23;
constexpr unsigned long WARMUP=300000, SAMPLE=5000, RECORD=60000, SEND=20000;
struct Data {float t,h; int a,b,status,valid; unsigned long id,uptime;};
Data latest{}, queue[30]; int head=0,count=0;
float ts[5],hs[5]; int as[5],bs[5],pos=0,n=0,nt=0,nh=0,pt=0,ph=0;
int candidate=0,confirm=0; unsigned long lastSample=0,lastRecord=0,lastSend=0,lastWifi=0;
void leds(){digitalWrite(GREEN,latest.status==1);digitalWrite(RED,latest.status==3);digitalWrite(YELLOW,latest.status==2||(latest.status==0&&(millis()/400)%2));}
void sample(){
 float t=dht.readTemperature(),h=dht.readHumidity(); int a=analogRead(MQ135),b=analogRead(MQ3);
 bool tv=isfinite(t)&&t>=0&&t<=60,hv=isfinite(h)&&h>=0&&h<=100;
 bool gas=a>0&&a<4095&&b>0&&b<4095;
 if(tv){ts[pt]=t;pt=(pt+1)%5;nt=min(nt+1,5);} if(hv){hs[ph]=h;ph=(ph+1)%5;nh=min(nh+1,5);}
 if(gas){as[pos]=a;bs[pos]=b;pos=(pos+1)%5;n=min(n+1,5);}
 float st=0,sh=0;int sa=0,sb=0;for(int i=0;i<nt;i++)st+=ts[i];for(int i=0;i<nh;i++)sh+=hs[i];for(int i=0;i<n;i++){sa+=as[i];sb+=bs[i];}
 latest.t=tv?st/nt:NAN;latest.h=hv?sh/nh:NAN;latest.a=gas?sa/n:-1;latest.b=gas?sb/n:-1;
 bool ready=gas&&n==5&&millis()>=WARMUP;latest.valid=(tv?1:0)|(hv?2:0)|(ready?4:0);
 int next=0;if(ready){int m=max(latest.a,latest.b);next=m>=2200?3:m>=1200?2:1;}
 if(!next){latest.status=0;candidate=0;confirm=0;}else{if(candidate!=next){candidate=next;confirm=1;}else if(confirm<2)confirm++;if(confirm>=2)latest.status=next;}
 latest.id++;latest.uptime=millis()/1000;
 Serial.printf("[SENSOR] #%lu T %.1f H %.1f MQ135 %d MQ3 %d status %d valid %d queue %d\n",latest.id,latest.t,latest.h,latest.a,latest.b,latest.status,latest.valid,count);
}
void enqueue(){if(!latest.id)return;if(count==30){head=(head+1)%30;count--;Serial.println("[OFFLINE] oldest dropped");}queue[(head+count)%30]=latest;count++;}
bool sendData(const Data &d){
 if(!strlen(THINGSPEAK_ROOT_CA)){Serial.println("[CLOUD] root CA belum diisi");return false;}
 WiFiClientSecure client;client.setCACert(THINGSPEAK_ROOT_CA);HTTPClient http;http.setTimeout(5000);
 if(!http.begin(client,"https://api.thingspeak.com/update"))return false;
 http.addHeader("Content-Type","application/x-www-form-urlencoded");String body="api_key="+String(THINGSPEAK_WRITE_API_KEY);
 if(isfinite(d.t))body+="&field1="+String(d.t,1);if(isfinite(d.h))body+="&field2="+String(d.h,1);
 if(d.a>=0)body+="&field3="+String(d.a);if(d.b>=0)body+="&field4="+String(d.b);
 body+="&field5="+String(d.id)+"&field6="+String(d.status)+"&field7="+String(d.uptime)+"&field8="+String(d.valid);
 int code=http.POST(body);String response=http.getString();http.end();bool ok=code==200&&response.toInt()>0;Serial.printf("[CLOUD] HTTP %d %s\n",code,ok?"SUCCESS":"FAILED");return ok;
}
void setup(){Serial.begin(115200);dht.begin();analogReadResolution(12);for(int p:{GREEN,YELLOW,RED}){pinMode(p,OUTPUT);digitalWrite(p,HIGH);}delay(1000);for(int p:{GREEN,YELLOW,RED})digitalWrite(p,LOW);WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(true);WiFi.begin(WIFI_SSID,WIFI_PASSWORD);configTime(0,0,"pool.ntp.org","time.nist.gov");}
void loop(){unsigned long now=millis();if(now-lastSample>=SAMPLE){lastSample=now;sample();}leds();if(now-lastWifi>=15000){lastWifi=now;if(WiFi.status()!=WL_CONNECTED)WiFi.reconnect();else Serial.println(WiFi.localIP());}if(now-lastRecord>=RECORD){lastRecord=now;enqueue();}if(count&&WiFi.status()==WL_CONNECTED&&time(nullptr)>1700000000&&now-lastSend>=SEND){lastSend=now;if(sendData(queue[head])){head=(head+1)%30;count--;}}delay(5);}
