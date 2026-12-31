// SAM Quality of Life Addon - an add-on for Screen Archer Menu 0.7.2 AE (samrim.dll).
//  1. Hides non-pose animation mods from Play Idle, and adds a pose search
//  2. Head tracking off also works with True Directional Movement
//  3. "Equip Weapon" takes a weapon from the NPC's inventory and draws it
//  4. Stops the first-person camera drift with Improved Camera SE 1.1.2
//  5. Favorites: a second press of Favorite removes the pose, and the Favorites page gets a Remove button
// Every part checks for its own target and stays off if that is missing or another build.
#define UNICODE
#include <windows.h>
#include <shlobj.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#define EXP __declspec(dllexport)
typedef struct { uint32_t dataVersion, pluginVersion; char name[256], author[256], email[252]; uint32_t indepEx, indep, compat[16], seReq; } VersionData;
EXP VersionData SKSEPlugin_Version = {1, 2, "SAM Quality of Life Addon", "", "", 1, 2|4, {0}, 0};
typedef struct { uint32_t skse, runtime, editor, isEditor; void*(*Query)(uint32_t); uint32_t(*Handle)(void); uint32_t(*Release)(void); } SKSE;
typedef struct { const char* sender; uint32_t type, len; void* data; } Msg;
typedef struct { uint32_t ver; char (*Register)(uint32_t, const char*, void(*)(Msg*)); } Messaging;

typedef struct { union { char b[16]; char* p; } u; uint64_t size, cap; } Str;   // MSVC std::string
typedef struct { Str name; uint32_t id, pad; } Mod;                             // 0x28 bytes
typedef struct { Mod *first, *last, *end; } Vec;
typedef struct { const char* p; uint64_t n; } View;
_Static_assert(sizeof(Mod)==0x28,"layout");

#define TIMESTAMP 0x6894c9a8
#define SIZEIMG   0x354000
#define CALLSITE  0xdad6e
#define COLLECT   0xe6380
#define CFGGET    0x1a02d0
#define OPDELETE  0x222888
#define CFGSET    0x1a5d40
#define CFGSAVE   0x1a3a80
#define REGSITE   0x18cebc
#define REGIDLE   0xe92d0
#define EVENTS    0xe36a0
#define SETGV     0x1d0cf0
#define MAGIC     0xfffffff0u
static uint8_t* sam; static HMODULE self;
static void* (*collect)(void*,void*,Vec*);

static wchar_t logPath[MAX_PATH+64]; static int logOn;
static void logf_(const char* f, ...){
    if(!logPath[0]){ wchar_t d[MAX_PATH]; if(FAILED(SHGetFolderPathW(0,CSIDL_PERSONAL,0,0,d))) return;
        _snwprintf(logPath,MAX_PATH+63,L"%s\\My Games\\Skyrim Special Edition\\SKSE\\SAMQualityOfLifeAddon.log",d); }
    char b[1024]; va_list a; va_start(a,f); int n=vsnprintf(b,sizeof b-2,f,a); va_end(a); if(n<0||n>(int)sizeof b-3) n=sizeof b-3; b[n++]='\r'; b[n++]='\n';
    HANDLE h=CreateFileW(logPath,logOn?FILE_APPEND_DATA:GENERIC_WRITE,FILE_SHARE_READ,0,logOn?OPEN_ALWAYS:CREATE_ALWAYS,0,0);
    if(h==INVALID_HANDLE_VALUE) return; logOn=1; DWORD w; WriteFile(h,b,n,&w,0); CloseHandle(h);
}
// ---- rules file ----
#define MAXR 512
typedef struct { char kind; char pat[128]; } Rule;   // 's' show, 'h' hide, 'w' auto word
static Rule rules[MAXR]; static int nr, autoOn, useTicks, tdmOn=1, eqOn=1, camOn=1;
static char low(char c){ return c>='A'&&c<='Z'?c+32:c; }
static int glob(const char* p,const char* s){ // case-insensitive * and ?
    const char *star=0,*ss=0;
    while(*s){ if(*p=='*'){star=p++;ss=s;} else if(*p=='?'||low(*p)==low(*s)){p++;s++;} else if(star){p=star+1;s=++ss;} else return 0; }
    while(*p=='*')p++; return !*p; }
static int has(const char* s,const char* w){ size_t n=strlen(w); for(;*s;s++){ size_t i=0; while(i<n&&s[i]&&low(s[i])==low(w[i]))i++; if(i==n) return 1; } return 0; }
static char* trim(char* s){ while(*s==' '||*s=='\t')s++; char* e=s+strlen(s); while(e>s&&(e[-1]==' '||e[-1]=='\t'||e[-1]=='\r'))*--e=0; return s; }
static void addRule(char k,const char* v){ if(nr<MAXR&&*v){ rules[nr].kind=k; strncpy(rules[nr].pat,v,127); rules[nr].pat[127]=0; nr++; } }
static int isOn(const char* v){ return !_stricmp(v,"on")||!_stricmp(v,"true")||!_stricmp(v,"yes")||!strcmp(v,"1"); }
static void loadRules(void){
    nr=0; autoOn=0; useTicks=1; tdmOn=eqOn=camOn=1; // no file: tick list only
    wchar_t p[MAX_PATH]; DWORD n=GetModuleFileNameW(self,p,MAX_PATH); if(!n||n>=MAX_PATH) return;
    wchar_t* dot=wcsrchr(p,L'.'); if(!dot) return; wcscpy(dot,L".txt");
    HANDLE h=CreateFileW(p,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0,OPEN_EXISTING,0,0);
    if(h==INVALID_HANDLE_VALUE){ logf_("Rules file not found; using SAM's tick list only"); return; }
    static char b[65536]; DWORD got=0; ReadFile(h,b,sizeof b-1,&got,0); CloseHandle(h); b[got]=0;
    char* s=b; if(!memcmp(s,"\xEF\xBB\xBF",3)) s+=3;
    while(s&&*s){ char* nl=strchr(s,'\n'); if(nl)*nl=0; char* l=trim(s); s=nl?nl+1:0;
        if(!*l||*l=='#'||*l==';') continue; char* c=strchr(l,':'); if(!c) continue; *c=0; char *k=trim(l),*v=trim(c+1);
        if(!_stricmp(k,"hide")) addRule('h',v); else if(!_stricmp(k,"show")) addRule('s',v);
        else if(!_stricmp(k,"auto")) autoOn=isOn(v); else if(!_stricmp(k,"use tick list")) useTicks=isOn(v); else if(!_stricmp(k,"tdm head tracking")) tdmOn=isOn(v);
        else if(!_stricmp(k,"equip weapon")) eqOn=isOn(v); else if(!_stricmp(k,"improved camera fix")) camOn=isOn(v);
        else if(!_stricmp(k,"auto words")){ char* w=v; while(w){ char* q=strchr(w,','); if(q)*q=0; addRule('w',trim(w)); w=q?q+1:0; } } }
}
static int listed(View v,const char* s,size_t n){ // exact entry in SAM's a|b|c list
    uint64_t i=0; while(v.p&&i<v.n){ uint64_t j=i; while(j<v.n&&v.p[j]!='|')j++; if(j-i==n&&!memcmp(v.p+i,s,n)) return 1; i=j+1; } return 0; }
static const char* decide(const char* s,size_t n,View ticks){ // 0 = keep, else reason
    for(int i=0;i<nr;i++) if(rules[i].kind=='s'&&glob(rules[i].pat,s)) return 0;
    for(int i=0;i<nr;i++) if(rules[i].kind=='h'&&glob(rules[i].pat,s)) return "hide rule";
    if(useTicks&&listed(ticks,s,n)) return "unticked in SAM";
    if(autoOn&&!useTicks){ for(int i=0;i<nr;i++) if(rules[i].kind=='w'&&has(s,rules[i].pat)) return 0; return "auto (not a pose mod by name)"; }
    return 0; }
// ---- automatic choice, made once per mod by setting SAM's own tickbox ----
static char known[65536]; static size_t kn; static int knownLoaded;
static int isKnown(const char* s,size_t n){ for(size_t i=0;i<kn;){ size_t j=i; while(j<kn&&known[j]!='\n')j++; size_t e=j; if(e>i&&known[e-1]=='\r')e--; if(e-i==n&&!memcmp(known+i,s,n)) return 1; i=j+1; } return 0; }
static int knownPath(wchar_t* p){ DWORD n=GetModuleFileNameW(self,p,MAX_PATH); if(!n||n>=MAX_PATH) return 0; wchar_t* d=wcsrchr(p,L'.'); if(!d) return 0; wcscpy(d,L"_known.txt"); return 1; }
static HANDLE openKnown(const wchar_t* p){ // the list made under an older name of this mod is used if there is no new one yet
    HANDLE h=CreateFileW(p,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0,OPEN_EXISTING,0,0); if(h!=INVALID_HANDLE_VALUE) return h;
    wchar_t q[MAX_PATH+32]; wcscpy(q,p); wchar_t* s=wcsrchr(q,L'\\'); if(!s) return h; static const wchar_t* old[]={L"SAMPosingEssentials_known.txt",L"SAMIdleFilter_known.txt"};
    for(int i=0;i<2&&h==INVALID_HANDLE_VALUE;i++){ wcscpy(s+1,old[i]); h=CreateFileW(q,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0,OPEN_EXISTING,0,0); }
    return h; }
static View readTicks(void){ View t={0,0},sec={"pose",4},key={"modfilter",9}; ((void*(*)(View*,View*,View*))(sam+CFGGET))(&t,&sec,&key); return t; }
static void autoTick(Vec* v){
    wchar_t p[MAX_PATH+16]; int havePath=knownPath(p), had=1;
    if(!knownLoaded){ knownLoaded=1; had=0; HANDLE h=havePath?openKnown(p):INVALID_HANDLE_VALUE;
        if(h!=INVALID_HANDLE_VALUE){ DWORD g=0; ReadFile(h,known,sizeof known-1,&g,0); CloseHandle(h); kn=g; had=g>0; } }
    View t=readTicks(); static char nt[65536]; if(t.n>=sizeof nt) return; memcpy(nt,t.p?t.p:"",t.n); size_t len=t.n;
    int keep=!had&&t.n>0; // choices already made in SAM before this version: respect every one of them
    int fresh=0,unt=0;
    for(Mod* m=v->first;m<v->last;m++){ size_t n=m->name.size; const char* c=m->name.cap>15?m->name.u.p:m->name.u.b;
        if(!n||isKnown(c,n)) continue; if(kn+n+2>=sizeof known) break;
        if(!keep&&!listed(t,c,n)){ int ok=0; for(int i=0;i<nr&&!ok;i++) ok=(rules[i].kind=='w'&&has(c,rules[i].pat))||(rules[i].kind=='s'&&glob(rules[i].pat,c));
            if(!ok){ if(len+n+1>=sizeof nt) break; if(len) nt[len++]='|'; memcpy(nt+len,c,n); len+=n; unt++; } }
        memcpy(known+kn,c,n); kn+=n; known[kn++]='\r'; known[kn++]='\n'; fresh++; }
    if(!fresh) return;
    if(unt){ View sec={"pose",4},key={"modfilter",9},val={nt,len}; ((void(*)(View*,View*,View*))(sam+CFGSET))(&sec,&key,&val); ((void(*)(void))(sam+CFGSAVE))(); }
    HANDLE h=havePath?CreateFileW(p,GENERIC_WRITE,FILE_SHARE_READ,0,CREATE_ALWAYS,0,0):INVALID_HANDLE_VALUE; int wr=0;
    if(h!=INVALID_HANDLE_VALUE){ DWORD w=0; wr=WriteFile(h,known,(DWORD)kn,&w,0)&&w==kn; CloseHandle(h); }
    logf_(keep?"Kept your existing ticks for %d mods":"%d new mods checked by the automatic filter",fresh); if(unt) logf_("%d of them were unticked in SAM; tick any you want back",unt);
    if(!wr) logf_("Warning: could not save the list of known mods");
}
static void filter(Vec* v){
    if(!v->first||v->first==v->last) return;
    loadRules(); if(useTicks&&autoOn) autoTick(v);
    View t={0,0}; if(useTicks) t=readTicks();
    static uint32_t seen; uint32_t sum=2166136261u; int hid=0,tot=(int)(v->last-v->first);
    static const char* why[4096]; if(tot>4096) return;
    for(int i=0;i<tot;i++){ Str* s=&v->first[i].name; const char* c=s->cap>15?s->u.p:s->u.b; why[i]=decide(c,s->size,t);
        for(uint64_t k=0;k<s->size;k++) sum=(sum^(uint8_t)c[k])*16777619u; sum=(sum^(why[i]?(uint8_t)why[i][0]:1))*16777619u; hid+=!!why[i]; }
    if(sum!=seen){ seen=sum; logf_("---- %d animation mods found, %d hidden ----",tot,hid);
        for(int i=0;i<tot;i++){ Str* s=&v->first[i].name; logf_("%s  %s%s%s",why[i]?"HIDDEN":"shown ",s->cap>15?s->u.p:s->u.b,why[i]?"   <- ":"",why[i]?why[i]:""); } }
    Mod* out=v->first; for(int i=0;i<tot;i++){ Mod* m=v->first+i;
        if(why[i]){ if(m->name.cap>15) ((void(*)(void*))(sam+OPDELETE))(m->name.u.p); } else { if(out!=m) memcpy(out,m,sizeof*m); out++; } }
    v->last=out;
}
static void* hook(void* ret,void* actor,Vec* v){ void* r=collect(ret,actor,v);
    Str* err=(Str*)ret; if(!((uint8_t*)ret)[0x20]||!err->size) filter(v); return r; }

static void* gameFn(uint64_t id){ return ((void*(*)(uint64_t*))(sam+0x57cb0))(&id); } // SAM's own Address Library lookup
static void* fixedStr(void** slot,const char* s){ if(!*slot) ((void*(*)(void*,const char*))gameFn(0x10e29))(slot,s); return *slot; } // interned, kept for good
// ---- TDM: its behavior patch ignores IsNPC, the switch SAM uses for head tracking, so set TDM's own switch as well ----
typedef char (*SetGV)(void*,void*,char);
static char hookGV(void* holder,void* name,char on){
    int isNpc=name&&*(char**)name&&!_stricmp(*(char**)name,"IsNPC");   // read first: the callee may release the string
    char r=((SetGV)(sam+SETGV))(holder,name,on);
    if(isNpc&&tdmOn&&holder&&(uint8_t*)holder!=((uint8_t*(*)(void))(sam+0x1cc980))()+0x38){ // the player is run by TDM itself
        static void* v; fixedStr(&v,"tdmHeadtrackingSKSE");
        if(v){ char ok=((SetGV)(sam+SETGV))(holder,&v,on); static int told; if(!told){ told=1; logf_(ok?"Head tracking: True Directional Movement's switch now follows SAM's":"Head tracking: no True Directional Movement patch on this actor (nothing else to do)"); } } }
    return r; }

// ---- pose search ----
typedef struct { Str name, ev; } Ev;                       // 0x40 bytes, as SAM stores them
typedef struct { Ev *first, *last, *end; } EvVec;
typedef struct { Str s; uint8_t has, pad[7]; } Err;
_Static_assert(sizeof(Ev)==0x40&&sizeof(Err)==0x28,"layout");
typedef void* (*Events)(void*,void*,uint32_t,EvVec*);
static char query[128];
static const char* cs(const Str* s){ return s->cap>15?s->u.p:s->u.b; }
static void delBig(void* p,uint64_t n){ if(n>=0x1000) p=((void**)p)[-1]; ((void(*)(void*))(sam+OPDELETE))(p); }
static void* newBig(uint64_t n){ void*(*nw)(uint64_t)=(void*)(sam+0x22284c); if(n<0x1000) return nw(n); void* o=nw(n+0x27); if(!o) return 0; void** p=(void**)(((uintptr_t)o+0x27)&~(uintptr_t)31); p[-1]=o; return p; }
static void freeErr(Err* e){ if(e->has&&e->s.cap>15) delBig(e->s.u.p,e->s.cap+1); e->has=0; }
static char* tagBuf; static char** tagLine; static int tagN;
static int byName(const void* a,const void* b){ return strcmp(*(char**)a,*(char**)b); }
static void loadTags(void){ // lines: name|tag,tag   or   @word=tag,tag   (all lower case)
    free(tagBuf); free(tagLine); tagBuf=0; tagLine=0; tagN=0;
    wchar_t p[MAX_PATH+16]; DWORD n=GetModuleFileNameW(self,p,MAX_PATH); if(!n||n>=MAX_PATH) return; wchar_t* d=wcsrchr(p,L'.'); if(!d) return; wcscpy(d,L"_tags.txt");
    HANDLE h=CreateFileW(p,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0,OPEN_EXISTING,0,0); if(h==INVALID_HANDLE_VALUE) return;
    DWORD sz=GetFileSize(h,0),got=0; if(sz&&sz<16u<<20&&(tagBuf=malloc(sz+1))){ if(!ReadFile(h,tagBuf,sz,&got,0)) got=0; tagBuf[got]=0; } CloseHandle(h); if(!tagBuf) return;
    int lines=1; for(char* c=tagBuf;*c;c++) lines+=*c=='\n'; if(!(tagLine=malloc(lines*sizeof(char*)))) return;
    char* s=tagBuf; if((uint8_t)*s==0xef) s+=3;
    while(s&&*s){ char* nl=strchr(s,'\n'); if(nl)*nl=0; char* l=trim(s); s=nl?nl+1:0; if(*l=='#'||!*l) continue; for(char* c=l;*c;c++) *c=low(*c);
        char* b=strchr(l,*l=='@'?'=':'|'); if(!b) continue; *b=0; tagLine[tagN++]=l; }
    qsort(tagLine,tagN,sizeof(char*),byName); }
static const char* tagsOf(const char* name){ char k[256]; size_t n=strlen(name); if(n>255||!tagLine) return 0; for(size_t i=0;i<=n;i++) k[i]=low(name[i]);
    int a=0,b=tagN-1; while(a<=b){ int m=(a+b)/2,c=strcmp(k,tagLine[m]); if(!c) return tagLine[m]+n+1; if(c<0) b=m-1; else a=m+1; } return 0; }
static int tagIs(const char* tags,const char* w,size_t n,int part){ // whole tag equals w, or (part) a word inside a tag starts with w
    for(const char* t=tags;t&&*t;){ const char* e=t; while(*e&&*e!=',')e++; if((size_t)(e-t)==n&&!memcmp(t,w,n)) return 1;
        if(part) for(const char* q=t;q<e;q++) if((q==t||q[-1]==' ')&&(size_t)(e-q)>=n&&!memcmp(q,w,n)) return 1;
        t=*e?e+1:e; } return 0; }
static int knownTag(const char* w,size_t n){ for(int i=0;i<tagN;i++) if(tagIs(tagLine[i]+strlen(tagLine[i])+1,w,n,0)) return 1; return 0; }
typedef struct { char w[64]; size_t n; int neg, exact; const char* syn; } Tok;
static int parse(const char* q,Tok* t,int max){ int k=0; while(*q&&k<max){ while(*q==' '||*q==','||*q=='\t')q++; if(!*q) break; Tok* o=t+k; memset(o,0,sizeof*o); if(*q=='-'&&q[1]&&q[1]!=' '){ o->neg=1; q++; }
        while(*q&&*q!=' '&&*q!=','&&*q!='\t'){ if(o->n<62) o->w[o->n++]=low(*q); q++; } static const char* skip[]={"on","in","a","the","with","and","of"}; int s=0; for(int i=0;i<7;i++) s|=!strcmp(o->w,skip[i]); if(s) continue;
        char a[70]="@"; strcat(a,o->w); o->exact=knownTag(o->w,o->n); if(!o->exact) o->syn=tagsOf(a); k++; } return k; }
static int hit(const Tok* t,const char* nm,const char* ev,const char* mod,const char* tags){
    if(tags){ if(t->exact&&tagIs(tags,t->w,t->n,0)) return 1; if(!t->exact&&!t->syn&&t->n>2&&tagIs(tags,t->w,t->n,1)) return 1;
        for(const char* s=t->syn;s&&*s;){ const char* e=s; while(*e&&*e!=',')e++; if(tagIs(tags,s,e-s,0)) return 1; s=*e?e+1:e; } if(t->exact||t->syn) return 0; }
    return has(nm,t->w)||has(ev,t->w)||has(mod,t->w); }
static void setStr(Str* s,const char* c){ size_t n=strlen(c); memset(s,0,sizeof*s); s->size=n; if(n<16){ s->cap=15; memcpy(s->u.b,c,n+1); } else { s->cap=n|15; s->u.p=newBig(s->cap+1); memcpy(s->u.p,c,n+1); } }
static void* hookEvents(void* ret,void* actor,uint32_t id,EvVec* out){
    Events orig=(Events)(sam+EVENTS); if(id!=MAGIC) return orig(ret,actor,id,out);
    memset(ret,0,sizeof(Err)); Err* er=ret; er->s.cap=15;
    static Ev* keep; static int cap; int n=0,seen=0; Tok tk[12]; int nt=0; if(query[0]){ loadTags(); nt=parse(query,tk,12); }
    Vec mods={0}; Err e={0};
    if(nt){ collect(&e,actor,&mods); int bad=e.has&&e.s.size; freeErr(&e); if(!bad) filter(&mods); }
    for(Mod* m=mods.first;m<mods.last;m++){ EvVec v={0}; memset(&e,0,sizeof e); orig(&e,actor,m->id,&v); freeErr(&e);
        for(Ev* x=v.first;x<v.last;x++){ seen++; const char *nm=cs(&x->name),*ev=cs(&x->ev),*tg=tagsOf(ev); if(!tg) tg=tagsOf(nm); int ok=1; for(int i=0;i<nt&&ok;i++) ok=hit(tk+i,nm,ev,cs(&m->name),tg)!=tk[i].neg; if(!ok) continue;
            if(n==cap){ Ev* q=realloc(keep,(cap+1024)*sizeof(Ev)); if(!q) break; keep=q; cap+=1024; }
            keep[n++]=*x; memset(x,0,sizeof*x); x->name.cap=x->ev.cap=15; } // take over the two strings, leave empty ones behind
        if(v.first){ ((void(*)(void*,void*,void*))(sam+0xae990))(v.first,v.last,&v); delBig(v.first,(uint8_t*)v.end-(uint8_t*)v.first); } }
    if(mods.first) ((void(*)(Vec*))(sam+0x36f30))(&mods);
    if(nt) logf_("Search \"%s\": %d of %d poses",query,n,seen);
    if(!n){ if(!cap){ keep=malloc(1024*sizeof(Ev)); if(!keep) return ret; cap=1024; } char b[200]; if(nt) snprintf(b,sizeof b,"Nothing found for: %s",query); else strcpy(b,"Press Search and type, e.g. sit pair"); setStr(&keep[0].name,b); setStr(&keep[0].ev,""); n=1; }
    uint64_t bytes=(uint64_t)n*sizeof(Ev); Ev* d=newBig(bytes); if(!d) return ret; memcpy(d,keep,bytes); out->first=d; out->last=out->end=d+n; return ret; }
static void onSearch(uint8_t* args){ // called by SAM's menu with the typed text
    uint8_t r[0x60]; ((void*(*)(void*,void*))(sam+0xd7380))(r,args);
    if(*(uint32_t*)(args+0x30)>=1){ void* a=((void*(*)(void*,uint64_t))(sam+0x1c6fe0))(args,0); 
        if((*(uint32_t*)((uint8_t*)a+8)&0x8f)==4){ const char* s=((const char*(*)(void*))(sam+0x1c6290))(a); if(s){ strncpy(query,s,sizeof query-1); query[sizeof query-1]=0; } } }
    ((void(*)(void*))(sam+0xd7470))(r); }
// ---- favorites: SAM can only add ----
typedef struct { wchar_t* p; uint64_t pad, size, cap; } WStr;   // MSVC std::wstring
#define FAVFILE 0x333150   // SAM's favorites.yaml: wide path, then its YAML tree at +0x30, file time at +0x130
#define FAVTREE 0x333180
#define NONE    (~0ull)
static uint8_t* favNode(uint8_t* base,uint64_t i){ return base+0x90*i; } // 48 value, 68 parent, 70 first, 78 last child, 80 next, 88 previous
#define N8(n,o) (*(uint64_t*)((n)+(o)))
static int unfavorite(const char* nm,size_t n){ // 1 = removed, 0 = was not a favorite, -1 = removed but could not be saved
    struct { uint8_t** tree; uint64_t id, seed[2]; } root; ((void*(*)(void*,void*))(sam+0x1fd430))(sam+FAVTREE,&root); View k={"idles",5};
    if(!root.tree||root.id==NONE) return 0; uint64_t p=((uint64_t(*)(void*,uint64_t,View*))(sam+0x1fcfe0))(root.tree,root.id,&k); if(p==NONE) return 0;
    uint8_t *b=*root.tree,*par=favNode(b,p); int hits=0;
    for(uint64_t i=N8(par,0x70),nx;i!=NONE;i=nx){ uint8_t* e=favNode(b,i); nx=N8(e,0x80); View v=*(View*)(e+0x48); if(v.n!=n||memcmp(v.p,nm,n)) continue;
        uint64_t pv=N8(e,0x88); if(pv!=NONE) N8(favNode(b,pv),0x80)=nx; else N8(par,0x70)=nx; if(nx!=NONE) N8(favNode(b,nx),0x88)=pv; else N8(par,0x78)=pv;
        N8(e,0x68)=N8(e,0x80)=N8(e,0x88)=NONE; hits++; }
    if(!hits) return 0;
    sam[0x333288]=0; int ok=((char(*)(void*))(sam+0x1a3920))(sam+FAVFILE);                    // same steps as SAM after adding one
    WStr* w=(WStr*)(sam+FAVFILE); uint64_t st[8]={0}; int e=((int(*)(void*,void*,uint32_t,uint32_t))(sam+0x21f858))(st,w->cap>7?(void*)w->p:(void*)w,0x21,0xffffffff);
    *(uint64_t*)(sam+0x333280)=e?0x8000000000000000ull:st[0]; return ok?1:-1; }
static void notice(const char* f,const char* nm){ char b[300]; snprintf(b,sizeof b,f,nm); Str s; setStr(&s,b); uint8_t v[0x18]; ((void*(*)(void*,const char*,Str*))(sam+0xe210))(v,"ShowNotification",&s);
    ((void(*)(void*))(sam+0x1c5aa0))(v); if(s.cap>15) delBig(s.u.p,s.cap+1); }
static int current(char* out,size_t max){ // the pose the selected actor is in, as SAM stores it in the favorites
    void* a=((void*(*)(void))(sam+0xd7a50))(); if(!a) return 0; uint8_t r[0x80]={0}; ((void*(*)(void*,void*))(sam+0xe4c20))(r,a); int ok=0;
    if(!r[0x48]){ Str* s=(Str*)(r+0x20); if(s->size&&s->size<max){ memcpy(out,cs(s),s->size); out[s->size]=0; ok=1; } } ((void(*)(void*))(sam+0xea060))(r); return ok; }
static int drop(uint8_t* args,int only){ // 1 = handled here
    char nm[256]; int have_=current(nm,sizeof nm), r=have_?unfavorite(nm,strlen(nm)):0; if(!r&&!only) return 0;
    uint8_t rs[0x60]; ((void*(*)(void*,void*))(sam+0xd7380))(rs,args);
    if(r){ notice(r>0?"%s removed from favorites":"%s removed, but favorites.yaml could not be saved",nm); logf_("Favorites: removed %s%s",nm,r>0?"":" (could not save the file)"); }
    else { *(uint32_t*)rs=2; ((void(*)(void*,const char*))(sam+0x1c6b90))(rs+0x10,have_?"This pose is not in your favorites":"Click a favorite to play it first, then press Remove"); }
    ((void(*)(void*))(sam+0xd7470))(rs); return 1; }
static void onFav(uint8_t* args){ if(!drop(args,0)) ((void(*)(void*))(sam+0xd9670))(args); } // not a favorite yet: SAM adds it
static void onUnfav(uint8_t* args){ drop(args,1); }
static int favOn;
static void hookReg(void*** proc){ ((void(*)(void*))(sam+REGIDLE))(proc); uint64_t key[4]={0};
    ((void*(*)(void*,const char*))(sam+0x1c5760))(key,"SearchIdles"); ((void(*)(void*,void*,void*))(*proc)[1])(proc,key,(void*)onSearch); ((void(*)(void*))(sam+0x1c5800))(key);
    if(favOn){ memset(key,0,sizeof key); ((void*(*)(void*,const char*))(sam+0x1c5760))(key,"RemoveFavoriteIdle"); ((void(*)(void*,void*,void*))(*proc)[1])(proc,key,(void*)onUnfav); ((void(*)(void*))(sam+0x1c5800))(key); } }

// ---- "Equip Weapon": equip from the inventory, reset a stuck drawn state, then draw ----
// SAM only sends the WeapEquip event. The game's behavior refuses it for NPCs that already count as "drawn",
// and with no weapon in the hand slot there is nothing to show.
typedef struct { uint32_t ver; void (*AddTask)(void*); } TaskIf;
static TaskIf* task;
typedef struct { uint32_t id; DWORD start, next, reset; } Job;
static Job jobs[8]; static volatile LONG working, queued;
static int notify(uint8_t* actor,void** slot,const char* ev){ void* h=actor+0x38; if(!fixedStr(slot,ev)) return 0; return ((char(**)(void*,void*))*(void**)h)[1](h,slot); }
static int sheathe(uint8_t* a){ static void* s; return notify(a,&s,"Unequip"); }
static int draw(uint8_t* a){ static void* s; return notify(a,&s,"WeapEquip"); }
static int isWeapon(const uint8_t* o){ // a real weapon the NPC can hold: not fists, not a bound or non-playable one
    return o&&o[0x1a]==41&&!(*(uint32_t*)(o+0x10)&0x24)&&!(*(uint16_t*)(o+0x198)&0x2000)&&!(o[0x19e]&0x80)&&o[0x19d]!=0; }
static int inHand(uint8_t* actor,uint8_t** best){ // 1 = a weapon is equipped already; otherwise *best = strongest one carried
    enum { MAX=512 }; static struct { uint8_t* o; int n; } it[MAX]; int k=0; *best=0;
    uint8_t* base=*(uint8_t**)(actor+0x40);
    if(base&&base[0x1a]==43){ uint8_t** l=*(uint8_t***)(base+0x90); uint32_t n=*(uint32_t*)(base+0x98);
        for(uint32_t i=0;l&&i<n&&k<MAX;i++) if(l[i]&&isWeapon(*(uint8_t**)(l[i]+8))){ it[k].o=*(uint8_t**)(l[i]+8); it[k++].n=*(int32_t*)l[i]; } }
    void** ch=((void**(*)(void*,char))(sam+0x1c52a0))(actor,0); int worn=0;
    if(ch) for(void** nd=ch[0];nd;nd=nd[1]){ uint8_t* e=nd[0]; if(!e||!isWeapon(*(uint8_t**)e)) continue;
        if(((char(*)(void*))(sam+0x1d1fd0))(e)) worn=1;
        int j=0; while(j<k&&it[j].o!=*(uint8_t**)e) j++; if(j==k){ if(k==MAX) continue; it[k].o=*(uint8_t**)e; it[k++].n=0; } it[j].n+=*(int32_t*)(e+0x10); }
    int top=-2; for(int j=0;j<k;j++){ int sc=it[j].o[0x19d]==8?-1:*(uint16_t*)(it[j].o+0xc8); if(it[j].n>0&&sc>top){ top=sc; *best=it[j].o; } } // staves last
    return worn; }
static int due(DWORD t){ return (int32_t)(GetTickCount()-t)>=0; }
static void step(void* self_){ // game thread
    for(int i=0;i<8;i++){ Job* j=jobs+i; if(!j->id||!due(j->next)) continue;
        uint8_t* a=((uint8_t*(*)(uint32_t))(sam+0x43880))(j->id);
        if(!a||a[0x1a]!=62||!*(void**)(a+0x68)){ j->id=0; continue; }          // left the area
        if(draw(a)){ logf_("Equip Weapon: %08X drew the weapon",j->id); j->id=0; continue; }
        if(due(j->start+15000)){ logf_("Equip Weapon: %08X still refuses to draw (casting, swimming, riding, or the game is paused)",j->id); j->id=0; continue; }
        if(due(j->reset)){ sheathe(a); j->reset=GetTickCount()+1500; j->next=GetTickCount()+700; } else j->next=GetTickCount()+100; }
    InterlockedExchange(&queued,0); }
static void nothing(void* self_){}
static void* const taskVt[2]={(void*)step,(void*)nothing}; static const void* taskObj=taskVt; // SKSE TaskDelegate: Run, Dispose
static DWORD WINAPI ticker(void* x){ // a task must not queue itself again (SKSE empties its queue in one go), so a small timer does it
    for(;;){ Sleep(100); int any=0; for(int i=0;i<8;i++) any|=jobs[i].id!=0; if(!any) break; if(!InterlockedExchange(&queued,1)) task->AddTask(&taskObj); }
    InterlockedExchange(&working,0); return 0; }
static void later(uint32_t id,DWORD ms){ Job* f=0; for(int i=0;i<8;i++) if(jobs[i].id==id) f=jobs+i; for(int i=0;i<8&&!f;i++) if(!jobs[i].id) f=jobs+i; if(!f||!task) return;
    DWORD t=GetTickCount(); f->start=t; f->next=t+ms; f->reset=t+ms+800; f->id=id;
    if(!InterlockedExchange(&working,1)){ HANDLE h=CreateThread(0,0,ticker,0,0,0); if(h) CloseHandle(h); else { working=0; f->id=0; } } }
static const char* argText(uint8_t* args){ if(*(uint32_t*)(args+0x30)<1) return 0; void* a=((void*(*)(void*,uint64_t))(sam+0x1c6fe0))(args,0);
    return (*(uint32_t*)((uint8_t*)a+8)&0x8f)==4?((const char*(*)(void*))(sam+0x1c6290))(a):0; }
static void onAnim(uint8_t* args){ // SAM's "SendAnimEvent"
    void (*orig)(void*)=(void*)(sam+0x184860); const char* ev=argText(args); uint8_t* a=0;
    if(ev&&!strcmp(ev,"WeapEquip")){ loadRules(); if(eqOn&&task) a=((uint8_t*(*)(void))(sam+0xd7a50))(); }
    if(!a||a[0x1a]!=62||a==((uint8_t*(*)(void))(sam+0x1cc980))()){ orig(args); return; } // the player works as before
    uint8_t r[0x60]; ((void*(*)(void*,void*))(sam+0xd7380))(r,args); uint32_t id=*(uint32_t*)(a+0x14); uint8_t* w;
    if(inHand(a,&w)){ if(draw(a)) logf_("Equip Weapon: %08X drew the weapon",id); else { sheathe(a); later(id,700); } }
    else if(w){ int was=sheathe(a); ((void(*)(void*,void*,char))(sam+0xf9f90))(a,w,1); logf_("Equip Weapon: gave %08X weapon %08X from the inventory",id,*(uint32_t*)(w+0x14)); later(id,was?900:400); }
    else { *(uint32_t*)r=2; ((void(*)(void*,const char*))(sam+0x1c6b90))(r+0x10,"This NPC has no weapon in the inventory"); logf_("Equip Weapon: %08X has no weapon",id); }
    ((void(*)(void*))(sam+0xd7470))(r); }

// ---- the Search page is added to SAM's own PlayIdle.yaml while SAM reads it, so no SAM file is replaced ----
static char* find(char* s,const char* w,char* end){ size_t n=strlen(w); for(;s+n<=end;s++) if(!memcmp(s,w,n)) return s; return 0; }
static char* addSearch(const char* in,size_t n,size_t* outN){ // returns 0 when there is nothing to do
    char *s=malloc(n+1),*o=malloc(n+4096); if(!s||!o){ free(s); free(o); return 0; }
    size_t m=0; for(size_t i=0;i<n;i++) if(in[i]!='\r') s[m++]=in[i]; s[m]=0; char *e=s+m,*r=0,*a,*l,*q;
    if(find(s,"IdleSearch",e)||!(a=find(s,"&playIdleContents\n",e))||!(l=find(a,"\nmenus:\n",e))) goto end;
    a+=18; int ind=0; while(a[ind]==' ') ind++; if(ind<1||ind>12) goto end;               // indent of the shared block
    char pad[16]; memset(pad,' ',ind); pad[ind]=0; char key[32]; snprintf(key,sizeof key,"%sload:",pad);
    for(q=a;q<l;){ int k=0; while(q[k]==' ')k++; if(q[k]!='\n'&&k<ind) break; if(!strncmp(q,key,strlen(key))) goto end; q=strchr(q,'\n'); if(!q) goto end; q++; }
    l+=8; int li=0; while(l[li]==' ') li++; if(l[li]!='-'||li>8) goto end; char lp[12]; memset(lp,' ',li); lp[li]=0;
    char* p=o; memcpy(p,s,a-s); p+=a-s; p+=sprintf(p,"%sload:\n%s  name: Search\n%s  menu:\n%s    name: IdleSearch\n",pad,pad,pad,pad);
    memcpy(p,a,l-a); p+=l-a;
    static const char* pg[]={"- menu:","    name: IdleSearch","    contents:","      <<: *playIdleContents","      load:","        name: Search","        entry:","          title: Search poses, e.g. sit pair","          sam:","            func: SearchIdles","            update: true","      save:","        name: $Favorite","        sam:","          func: FavoriteIdle",
        "      get:","        sam:","          func: GetIdleEvents","          args:","          - uint: 4294967280","      set:","        sam:","          func: PlayIdle","          index: true","          value: true","          args:","          - uint: 4294967280"};
    for(size_t i=0;i<sizeof pg/sizeof*pg;i++) p+=sprintf(p,"%s%s\n",lp,pg[i]);
    static const char old[]="name: $RandomSettings",lab[]="name: Show/Hide Animation Mods"; char* x=find(l,old,e); // that page is SAM's tick list of mods
    if(x){ memcpy(p,l,x-l); p+=x-l; memcpy(p,lab,sizeof lab-1); p+=sizeof lab-1; l=x+sizeof old-1; }
    memcpy(p,l,e-l); p+=e-l; *p=0;
    if(favOn&&(x=strstr(o,"name: IdleFavorites\n"))){ // give the Favorites page a Remove button, unless it has something there
        char *z=strstr(x,"- menu:"),*y=strstr(x,"<<: *playIdleContents\n"),*sv=strstr(x,"save:");
        if(y&&(!z||y<z)&&(!sv||(z&&sv>z))){ int c=0; while(y-c>o&&y[-c-1]==' ')c++; y+=strlen("<<: *playIdleContents\n"); char a[400];
            int m2=c<20?snprintf(a,sizeof a,"%*ssave:\n%*s  name: Remove\n%*s  sam:\n%*s    func: RemoveFavoriteIdle\n%*s    update: true\n",c,"",c,"",c,"",c,"",c,""):0;
            memmove(y+m2,y,p-y+1); memcpy(y,a,m2); p+=m2; } }
    *outN=p-o; r=o;
end: free(s); if(!r) free(o); return r; }
static void* hookLoad(void* ret,uint8_t* file,void* tree){
    void* (*orig)(void*,void*,void*)=(void*)(sam+0x1db1f0); WStr* w=(WStr*)(file+0x20); const wchar_t* path=w->cap>7?w->p:(wchar_t*)w;
    if(w->size<13||w->size>2000||_wcsicmp(path+w->size-13,L"PlayIdle.yaml")) return orig(ret,file,tree);
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,0,0); if(h==INVALID_HANDLE_VALUE) return orig(ret,file,tree);
    static char b[262144]; DWORD g=0; ReadFile(h,b,sizeof b,&g,0); CloseHandle(h); size_t n=0; char* t=g<sizeof b?addSearch(b,g,&n):0;
    if(!t){ logf_("Search: Play Idle's menu file already has a Search page or something else in its place, so it is left as it is"); return orig(ret,file,tree); }
    wchar_t tmp[MAX_PATH+40]; DWORD k=GetTempPathW(MAX_PATH,tmp); if(!k||k>=MAX_PATH){ free(t); return orig(ret,file,tree); } wcscat(tmp,L"SAMQualityOfLifeAddon_PlayIdle.yaml");
    h=CreateFileW(tmp,GENERIC_WRITE,0,0,CREATE_ALWAYS,0,0); int ok=0; if(h!=INVALID_HANDLE_VALUE){ DWORD x=0; ok=WriteFile(h,t,(DWORD)n,&x,0)&&x==n; CloseHandle(h); } free(t);
    if(!ok){ logf_("Search: could not write a temporary file, so the Search page is missing"); return orig(ret,file,tree); }
    uint8_t f[0x40]={0}; WStr* c=(WStr*)(f+0x20); c->p=tmp; c->size=wcslen(tmp); c->cap=c->size<8?8:c->size; // the loader only reads the path
    void* r=orig(ret,f,tree); DeleteFileW(tmp); logf_("Search page added to Play Idle"); return r; }

// ---- Improved Camera SE: its height offset piles up on frames where the game does not refresh the first-person camera ----
typedef struct { float x,y,z; } P3;
#define IC_TS   0x670ab16d
#define IC_SZ   0x166000
#define IC_FUNC 0x153aa0
static void (*icOrig)(uint8_t*); static P3 clean; static int have, active, camLogs;
static int same(float a,float b){ return !memcmp(&a,&b,4); }
static void hookCam(uint8_t* cam){
    uint8_t* root=cam?*(uint8_t**)(cam+0x20):0; if(!root){ icOrig(cam); have=0; return; }
    P3 before=*(P3*)(root+0x6c); icOrig(cam);
    root=*(uint8_t**)(cam+0x20); uint8_t* st=*(uint8_t**)(cam+0x28);
    if(!root||!st||*(uint32_t*)(st+0x18)!=0){ have=active=0; return; } // only real first person
    P3* p=(P3*)(root+0x6c); int stale=same(p->x,before.x)&&same(p->y,before.y)&&same(p->z,before.z);
    if(have&&stale&&same(p->x,clean.x)&&same(p->y,clean.y)&&!same(p->z,clean.z)){
        if(!active&&camLogs<40){ camLogs++; logf_("Camera: stopped a drift of %d/1000 units per frame",(int)((p->z-clean.z)*1000.0f)); }
        active=1; p->z=clean.z; return; }
    if(!stale) active=0;
    clean=*p; have=1; }
EXP int InstallCameraFix(void){
    if(icOrig) return 1; loadRules(); if(!camOn){ logf_("Improved Camera fix: off in the settings file"); return 0; }
    if(GetModuleHandleW(L"ImprovedCameraDriftFix.dll")){ logf_("Improved Camera fix: the separate Drift Fix mod is installed and does this already; you can remove it"); return 0; }
    uint8_t* m=(uint8_t*)GetModuleHandleW(L"ImprovedCameraSE.dll"); if(!m){ logf_("Improved Camera fix: not needed (Improved Camera SE is not installed)"); return 0; }
    IMAGE_NT_HEADERS* nt=(IMAGE_NT_HEADERS*)(m+((IMAGE_DOS_HEADER*)m)->e_lfanew);
    if(nt->FileHeader.TimeDateStamp!=IC_TS||nt->OptionalHeader.SizeOfImage!=IC_SZ||memcmp(m+0x6ea80,"\xff\x15",2)||*(int32_t*)(m+0x6ea82)!=IC_FUNC-0x6ea86||memcmp(m+0x782c1,"\xf3\x44\x0f\x58\x5b\x74",6)){
        logf_("Improved Camera fix: off, because this is not the Improved Camera SE 1.1.2 it was made for"); return 0; }
    void** v=(void**)(m+IC_FUNC); if(!*v){ logf_("Improved Camera fix: off, its camera hook is not there"); return 0; }
    icOrig=(void(*)(uint8_t*))*v; InterlockedExchangePointer(v,(void*)hookCam); logf_("Improved Camera fix: on"); return 1; }

static int isCall(uint32_t site,uint32_t target){ return sam[site]==0xe8&&*(int32_t*)(sam+site+1)==(int32_t)(target-(site+5)); }
static int sig(uint32_t at,const char* b,size_t n){ return !memcmp(sam+at,b,n); }
static uint8_t* page; static int used;
static int patchAt(uint32_t at,void* fn){ uint8_t* st=page+16*used++; memcpy(st,"\xff\x25\0\0\0\0",6); memcpy(st+6,&fn,8); int32_t rel=(int32_t)(st-(sam+at+4)); DWORD o; // 4-byte displacement at the end of an instruction
    if(!VirtualProtect(sam+at,4,PAGE_EXECUTE_READWRITE,&o)) return 0; memcpy(sam+at,&rel,4); VirtualProtect(sam+at,4,o,&o); FlushInstructionCache(GetCurrentProcess(),sam+at,4); return 1; }
static int patch(uint32_t site,void* fn){ return patchAt(site+1,fn); }
EXP int InstallSAMQualityOfLifeAddon(void){
    if(GetModuleHandleW(L"SAMIdleFilter.dll")||GetModuleHandleW(L"SAMPosingEssentials.dll")){ logf_("An older version (SAM Idle Filter or SAM Posing Essentials) is still installed. Remove it, then this mod can work"); return 0; }
    sam=(uint8_t*)GetModuleHandleW(L"samrim.dll"); if(!sam){ logf_("Screen Archer Menu (samrim.dll) is not loaded; the SAM features are off"); return 0; }
    IMAGE_NT_HEADERS* nt=(IMAGE_NT_HEADERS*)(sam+((IMAGE_DOS_HEADER*)sam)->e_lfanew);
    if(nt->FileHeader.TimeDateStamp!=TIMESTAMP||nt->OptionalHeader.SizeOfImage!=SIZEIMG||
       !sig(COLLECT,"\x48\x89\x5c\x24\x20\x55\x56\x57",8)||!sig(CFGGET,"\x40\x53\x48\x83\xec\x50",6)||!sig(CFGSET,"\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10",10)||!sig(CFGSAVE,"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x50",10)){
        logf_("This is not Screen Archer Menu 0.7.2 AE, so the SAM features are switched off (SAM itself is unaffected)"); return 0; }
    for(uintptr_t d=0x10000;!page&&d<0x70000000;d+=0x10000){
        if((uintptr_t)sam>d) page=VirtualAlloc(sam-d,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);
        if(!page) page=VirtualAlloc(sam+SIZEIMG+d,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE); }
    if(!page){ logf_("Could not allocate hook memory; the SAM features are off"); return 0; }
    collect=(void*)(sam+COLLECT); loadRules();
    int f=isCall(CALLSITE,COLLECT)&&patch(CALLSITE,(void*)hook);
    int s=isCall(REGSITE,REGIDLE)&&isCall(0xdb61f,EVENTS)&&isCall(0xe897a,EVENTS)&&sig(0xd7380,"\x48\x89\x5c\x24\x10",5);
    s=s&&isCall(0x143689,0x1db1f0)&&sig(0x1db241,"\x49\x8d\x56\x20\x49\x83\x7e\x38\x07",9);
    if(s) s=patch(0x143689,(void*)hookLoad)&&patch(0xdb61f,(void*)hookEvents)&&patch(0xe897a,(void*)hookEvents)&&patch(REGSITE,(void*)hookReg);
    favOn=s&&!memcmp(sam+0xe948d,"\x4c\x8d\x05\xdc\x01\xff\xff",7)&&sig(0xd9670,"\x48\x8b\xd1\x48\x8d\x4c\x24\x10",8)&&isCall(0xdc0d5,0x19d7c0)&&isCall(0x19d9b7,0x1a3920)&&isCall(0x19d9e0,0x21f858)&&isCall(0x19d7f9,0x1fd430)&&isCall(0x19d81e,0x1fcfe0)&&isCall(0xdbe20,0xe4c20)&&isCall(0xdbf46,0xea060)&&isCall(0xdc16d,0xe210)&&isCall(0xdc177,0x1c5aa0);
    if(favOn) favOn=patchAt(0xe948d+3,(void*)onFav); // the function address SAM registers as "FavoriteIdle"
    int t=isCall(0x185674,SETGV)&&isCall(0x1891f4,SETGV)&&patch(0x185674,(void*)hookGV)&&patch(0x1891f4,(void*)hookGV);
    int q=!memcmp(sam+0x188ac9,"\x4c\x8d\x05\x90\xbd\xff\xff",7)&&sig(0xf9f90,"\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10",10)&&sig(0x1c52a0,"\x48\x89\x5c\x24\x10\x48\x89\x74\x24\x18",10)&&sig(0x1d1fd0,"\x40\x53\x48\x83\xec\x20\x33\xc0",8)&&sig(0x43880,"\x48\x89\x5c\x24\x08",5)&&sig(0xd7a50,"\x48\x89\x5c\x24\x10",5);
    if(q) q=patchAt(0x188ac9+3,(void*)onAnim); // the function address SAM registers as "SendAnimEvent"
    DWORD o; VirtualProtect(page,4096,PAGE_EXECUTE_READ,&o); FlushInstructionCache(GetCurrentProcess(),page,4096);
    logf_("SAM Quality of Life Addon 1.1. Filter: %s. Search: %s. Head tracking for True Directional Movement: %s. Equip Weapon: %s. Remove favorites: %s.",f?"on":"FAILED",s?"on":"FAILED",t?(tdmOn?"on":"off in the settings file"):"FAILED",q?(eqOn?"on":"off in the settings file"):"FAILED",favOn?"on":"FAILED"); return f; }
static void onMsg(Msg* m){ if(!m) return; if(m->type==1) InstallSAMQualityOfLifeAddon(); else if(m->type==8) InstallCameraFix(); } // all plugins loaded; game data loaded
EXP char SKSEPlugin_Load(const SKSE* s){ if(s->isEditor) return 0; Messaging* m=s->Query(5); task=s->Query(4); return m&&m->Register(s->Handle(),"SKSE",onMsg); }
BOOL WINAPI DllMain(HINSTANCE h,DWORD r,void* x){ if(r==DLL_PROCESS_ATTACH){ self=h; DisableThreadLibraryCalls(h);} return 1; }
