// Fake REFramework for testing DD2 Lua Boost outside the game. It has its own copy of Lua 5.4.3, a model of the Lua bindings
// in REFramework 22c713c (src/mods/bindings/Sdk.cpp), a small fake DD2 world, and the plugin API the DLL talks to.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <chrono>
#ifndef CXX_LUA   // CXX_LUA: this copy of Lua is built as C++ and raises errors with throw instead of longjmp
extern "C" {
#endif
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#ifndef CXX_LUA
}
#endif
#include "reframework/API.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/mman.h>
#endif
typedef lua_State LS; typedef lua_CFunction CF; typedef lua_Integer I;
#define REG LUA_REGISTRYINDEX
#define UPV(i) lua_upvalueindex(i)
#define pop(L,n) lua_settop(L,-(n)-1)
enum{TNIL=0,TBOOL=1,TLUD=2,TNUM=3,TSTR=4,TTAB=5,TFUN=6,TUD=7};
using sv=std::string_view; static uint64_t fnv(const char*s,size_t n){uint64_t h=1469598103934665603ull;for(size_t i=0;i<n;i++){h^=(uint8_t)s[i];h*=1099511628211ull;}return h;}
static double now(){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();}
static int GAME=250; static uint64_t n_engine; __attribute__((noinline)) static void work(){n_engine++;for(volatile int i=0;i<GAME;i++);}
static uint64_t n_call,n_obj,n_field,n_idx;
enum RK{R_NIL,R_BOOL,R_INT,R_NUM,R_STR,R_VEC,R_QUAT,R_MAT,R_OBJ,R_THROW};
struct Type; struct Obj{Type*t;void*a=nullptr;int idx=0;};
struct Ret{RK k=R_NIL;bool b=false;I i=0;double n=0;const char*s=nullptr;float v[16]={};Obj*o=nullptr;};
struct Arg{int k;I i;double n;float*v;Obj*o;};
typedef void(*H)(Obj*,Arg*,int,Ret&);
struct Method{std::string name;H h;Type*ret;std::vector<Type*>params;Type*decl;bool stat=false;}; struct Field{std::string name;H h;Type*type;};
struct Type{std::string full;uint32_t index;std::vector<Method*>ms;std::vector<Field*>fs;Type*under=nullptr;int vm=1;bool vt=false;};
static std::map<std::string,Type*>T; static std::vector<Type*>Tv; static std::set<const void*>Tset;
static Type* ty(const char*n){auto&t=T[n];if(!t){t=new Type{n,(uint32_t)Tv.size(),{},{}};Tv.push_back(t);Tset.insert(t);sv s=n;
  static const std::set<sv>prim{"System.Void","System.Boolean","System.SByte","System.Byte","System.Int16","System.UInt16","System.Int32","System.UInt32","System.Int64","System.UInt64","System.Single","System.Double","via.vec2","via.vec3","via.vec4","via.Quaternion","via.mat4","test.Struct"};
  static const std::set<sv>en{"app.PartSwapper.Parts","app.CharacterEditDefine.SwapPrepare.InstatiateType","app.PawnManager.PawnID","app.CharacterID","test.Enum"};
  if(prim.count(s)||en.count(s)){t->vt=true;t->vm=5;}else if(s=="System.String")t->vm=3;else if(s.size()>2&&s.substr(s.size()-2)=="[]")t->vm=2; if(en.count(s))t->under=ty(s=="app.CharacterID"?"System.UInt32":"System.Int32");}return t;}
// managed strings
struct StrObj:Obj{int len;char16_t d[1];}; static std::map<std::string,StrObj*>strs;
static StrObj* mstr(const std::string&s){auto&p=strs[s];if(!p){std::u16string w;for(size_t i=0;i<s.size();){unsigned char c=s[i];uint32_t ch;int n=c<0x80?1:c<0xE0?2:c<0xF0?3:4;ch=n==1?c:c&(0xFF>>(n+1));for(int k=1;k<n;k++)ch=ch<<6|(s[i+k]&63);i+=n;if(ch>=0x10000){ch-=0x10000;w+=(char16_t)(0xD800+(ch>>10));w+=(char16_t)(0xDC00+(ch&1023));}else w+=(char16_t)ch;}
  p=(StrObj*)calloc(1,sizeof(StrObj)+w.size()*2+2);p->t=ty("System.String");p->len=(int)w.size();memcpy(p->d,w.data(),w.size()*2);}return p;}
static std::string narrow(const char16_t*w){std::string r;for(;*w;w++){uint32_t c=*w;if(c>=0xD800&&c<0xDC00&&w[1]){c=0x10000+((c-0xD800)<<10)+(w[1]-0xDC00);w++;}if(c<0x80)r+=(char)c;else if(c<0x800){r+=(char)(0xC0|c>>6);r+=(char)(0x80|(c&63));}else if(c<0x10000){r+=(char)(0xE0|c>>12);r+=(char)(0x80|(c>>6&63));r+=(char)(0x80|(c&63));}else{r+=(char)(0xF0|c>>18);r+=(char)(0x80|(c>>12&63));r+=(char)(0x80|(c>>6&63));r+=(char)(0x80|(c&63));}}return r;}
static std::shared_mutex mm,fm,nm; static std::unordered_map<const Type*,std::unordered_map<size_t,Method*>>g_m; static std::unordered_map<const Type*,std::unordered_map<size_t,Field*>>g_f; static std::unordered_map<uint32_t,std::string>g_n;
static std::set<std::string>missing;
static Method* get_method(const Type*t,sv n){size_t h=fnv(n.data(),n.size());{std::shared_lock _{mm};auto i=g_m.find(t);if(i!=g_m.end()){auto j=i->second.find(h);if(j!=i->second.end())return j->second;}}
  Method*r=nullptr;for(auto m:t->ms)if(m->name==n)r=m;std::unique_lock _{mm};if(!r)missing.insert(t->full+":"+std::string(n));return g_m[t][h]=r;}
static Field* get_field(const Type*t,sv n){size_t h=fnv(n.data(),n.size());{std::shared_lock _{fm};auto i=g_f.find(t);if(i!=g_f.end()){auto j=i->second.find(h);if(j!=i->second.end())return j->second;}}
  Field*r=nullptr;for(auto m:t->fs)if(m->name==n)r=m;std::unique_lock _{fm};if(!r)missing.insert(t->full+"."+std::string(n));return g_f[t][h]=r;}
static std::string full_name(const Type*t){{std::shared_lock _{nm};auto i=g_n.find(t->index);if(i!=g_n.end())return i->second;}std::unique_lock _{nm};return g_n[t->index]=t->full;}


// ---- metatables: registry keyed by name like sol2, wrappers hold a pointer first ----
static const char*MO="sol.REManagedObject*",*MTR="sol.RETransform*",*MAR="sol.sdk::SystemArray*",*MV="sol.glm::vec<3, float, glm::packed_highp>",*MV2="sol.glm::vec<2, float, glm::packed_highp>",*MV4="sol.glm::vec<4, float, glm::packed_highp>",*MQ="sol.glm::qua<float, glm::packed_highp>",*MM="sol.glm::mat<4, 4, float, glm::packed_highp>",*MT="sol.sdk::RETypeDefinition*",*MMD="sol.sdk::REMethodDefinition*",*MF="sol.sdk::REField*",*MVT="sol.ValueType";
static bool is_mt(LS*L,int i,const char*name){if(!lua_getmetatable(L,i))return false;lua_getfield(L,REG,name);bool r=lua_rawequal(L,-1,-2);pop(L,2);return r;}
static bool is_obj(LS*L,int i){return lua_type(L,i)==TUD&&(is_mt(L,i,MO)||is_mt(L,i,MTR)||is_mt(L,i,MAR));}
struct Ref{LS*L;int r;Ref(LS*l):L(l),r(luaL_ref(l,REG)){}Ref(const Ref&o):L(o.L){lua_rawgeti(L,REG,o.r);r=luaL_ref(L,REG);}~Ref(){luaL_unref(L,REG,r);}void push()const{lua_rawgeti(L,REG,r);}};
static uint64_t n_wrap; static bool NEWREF; static char k_objs,k_refs,k_ut;
static void new_obj(LS*L,Obj*o){n_wrap++;*(Obj**)lua_newuserdatauv(L,8,1)=o;lua_getfield(L,REG,o->t->vm==2?MAR:o->t->full=="via.Transform"?MTR:MO);lua_setmetatable(L,-2);
  lua_getglobal(L,"_sol_lua_push_ref_counts");lua_pushinteger(L,(I)o);lua_pushvalue(L,-1);lua_rawget(L,-3);I c=lua_tointegerx(L,-1,0);pop(L,1);lua_pushinteger(L,c+1);lua_rawset(L,-3);pop(L,1);
  lua_getglobal(L,"_sol_lua_push_objects");lua_pushinteger(L,(I)o);lua_pushvalue(L,-3);lua_rawset(L,-3);pop(L,1);}
static int obj_gc(LS*L){Obj*o=*(Obj**)lua_touserdata(L,1);lua_getglobal(L,"_sol_lua_push_ref_counts");lua_pushinteger(L,(I)o);lua_pushvalue(L,-1);lua_rawget(L,-3);I c=lua_tointegerx(L,-1,0);pop(L,1);if(c>1)lua_pushinteger(L,c-1);else lua_pushnil(L);lua_rawset(L,-3);return 0;}
static void push_obj(LS*L,Obj*o){n_obj++;if(!o){lua_pushnil(L);return;}if(NEWREF){lua_rawgetp(L,REG,&k_objs);if(lua_rawgeti(L,-1,(I)o)!=TNIL){lua_remove(L,-2);return;}pop(L,2);new_obj(L,o);return;}lua_getglobal(L,"_sol_lua_push_objects");Ref tab(L);tab.push();lua_pushinteger(L,(I)o);lua_rawget(L,-2);Ref ob(L);pop(L,1);ob.push();bool nil=lua_type(L,-1)==TNIL;pop(L,1);if(!nil){ob.push();return;}new_obj(L,o);}
static void push_ud(LS*L,const char*mt,const float*v,int n){char*m=(char*)lua_newuserdatauv(L,8+15+n*4,1);float*d=(float*)(((uintptr_t)m+8+15)&~(uintptr_t)15);*(float**)m=d;memcpy(d,v,n*4);lua_getfield(L,REG,mt);lua_setmetatable(L,-2);}
static float* vp(LS*L,int i){return *(float**)lua_touserdata(L,i);}
static void push_ret(LS*L,Ret&r,Type*t){switch(r.k){case R_BOOL:lua_pushboolean(L,r.b);break;case R_INT:lua_pushinteger(L,r.i);break;case R_NUM:lua_pushnumber(L,r.n);break;case R_STR:{if(!r.s){lua_pushnil(L);break;}std::string s=narrow(mstr(r.s)->d);lua_pushlstring(L,s.data(),s.size());break;}
  case R_VEC:push_ud(L,MV,r.v,3);break;case R_QUAT:push_ud(L,MQ,r.v,4);break;case R_MAT:push_ud(L,MM,r.v,16);break;case R_OBJ:push_obj(L,r.o);break;default:if(t==ty("System.Void")||t==ty("test.Struct")){float z[4]={};push_ud(L,MVT,z,1);}else lua_pushnil(L);}}
static void parse_data(LS*L,Ret&r,Type*t){std::string n=full_name(t->under?t->under:t);volatile uint64_t h=fnv(n.data(),n.size());(void)h;push_ret(L,r,t);{int x=luaL_ref(L,REG);lua_rawgeti(L,REG,x);luaL_unref(L,REG,x);}}
static Obj* real_obj(LS*L,const Ref&o){o.push();bool nil=lua_type(L,-1)==TNIL;pop(L,1);if(nil)return nullptr;o.push();bool ok=is_mt(L,-1,MO);(void)ok;pop(L,1);o.push();Obj*p=*(Obj**)lua_touserdata(L,-1);pop(L,1);return p;}
static int num_kind(Type*t){if(t->under)t=t->under;const auto&n=t->full;if(n=="System.Single"||n=="System.Double")return 1;static const std::set<std::string>in{"System.Boolean","System.Char","System.SByte","System.Byte","System.Int16","System.UInt16","System.Int32","System.UInt32","System.Int64","System.UInt64"};return in.count(n)?2:0;}
static int build_args(LS*L,int from,Arg*a,Method*m){int n=lua_gettop(L)-from+1;for(int k=0;k<n&&k<8;k++){int i=from+k;Arg&g=a[k];g={};int t=lua_type(L,i);g.k=t;if(t==TBOOL)g.i=lua_toboolean(L,i);else if(t==TNUM){int kd=NEWREF&&k<(int)m->params.size()?num_kind(m->params[k]):0;if(lua_isinteger(L,i)&&kd!=1)g.i=lua_tointegerx(L,i,0);else if(kd==2)g.i=(I)lua_tonumberx(L,i,0);else{double d=lua_tonumberx(L,i,0);memcpy(&g.i,&d,8);}memcpy(&g.n,&g.i,8);}
    else if(t==TSTR)g.o=mstr(lua_tostring(L,i));else if(t==TUD){for(const char*m:{MV2,MV,MV4,MM,MQ})if(is_mt(L,i,m)){g.v=vp(L,i);break;}if(!g.v)g.o=*(Obj**)lua_touserdata(L,i);}}return n;}
static int err(LS*L,const char*m){lua_pushstring(L,m);return lua_error(L);}
static int call_direct(LS*L,const Ref&o0,Method*m,int from,bool&bad){Ref o(o0);Obj*p=real_obj(L,o);Arg a[8];int n=build_args(L,from,a,m);Ret r;if(n==(int)m->params.size()){work();m->h(p,a,n,r);}if(r.k==R_THROW){bad=true;return 0;}if(m->ret==ty("System.Void"))r.k=R_NIL;parse_data(L,r,m->ret);return 1;}
static Obj* freed();static int slow_call(LS*L){n_call++;if(!is_obj(L,1))return err(L,"bad self");if(*(Obj**)lua_touserdata(L,1)==freed())return err(L,"fault");bool bad=false;int res;{Obj*o=*(Obj**)lua_touserdata(L,1);const char*n=lua_tolstring(L,2,0);if(!n)return err(L,"bad name");push_obj(L,o);Ref ob(L);Obj*p=real_obj(L,ob);Ref ob2(ob);Method*m=get_method(p->t,n);if(!m){lua_pushnil(L);res=1;}else res=call_direct(L,ob2,m,3,bad);}if(bad)return err(L,"lua: error: Invoke threw an exception");return res;}
static int slow_field(LS*L){n_field++;if(!is_obj(L,1))return err(L,"bad self");if(*(Obj**)lua_touserdata(L,1)==freed())return err(L,"fault");Obj*o=*(Obj**)lua_touserdata(L,1);const char*n=lua_tolstring(L,2,0);push_obj(L,o);Ref ob(L);Ref ob2(ob);Field*f=get_field(o->t,n);if(!f){lua_pushnil(L);return 1;}Obj*p=real_obj(L,ob2);Ret r;f->h(p,nullptr,0,r);parse_data(L,r,f->type);return 1;}
// ---- world ----
#define NJ 120
#define NC 8
struct Joint:Obj{float lp[3]={0,0,0},lq[4]={1,0,0,0},ls[3]={1,1,1},base[3]={0,0,0};const char*name;Joint*parent=nullptr;};
struct Char{Obj ch,go,tf,ja,sw,item,mesh,holder,lg,ctrl,ctx,pawn,eye,eyemesh,eyemat;Joint j[NJ];Obj ctf[NC],cgo[NC];float pos[3];int id;std::string search;Obj go2[2],me2[2],so;Obj*hold[2]={};Obj*pend=nullptr;int cur=0,t_swap=-1,t_ready=0;bool busy=false;};
static std::vector<Char*>C; static Obj cm,pm,gm,pam,dm,scene,smgr,plist,charr,cam,camgo,camtf; static std::map<std::string,Obj*>typeobj;
static std::vector<std::string>names;
static Char* cof(Obj*o){return(Char*)o->a;}
static void wpos(Joint*j,float*v){Char*c=cof(j);for(int i=0;i<3;i++)v[i]=c->pos[i]+c->j[0].lp[i]+(j->idx?j->base[i]+j->lp[i]:0);}
static void O(Ret&r,Obj*o){r.k=o?R_OBJ:R_NIL;r.o=o;} static void B(Ret&r,bool b){r.k=R_BOOL;r.b=b;} static void N(Ret&r,I i){r.k=R_INT;r.i=i;} static void S(Ret&r,const char*s){r.k=R_STR;r.s=s;} static void V(Ret&r,const float*v){r.k=R_VEC;memcpy(r.v,v,12);}
static void M(const char*t,const char*n,const char*ret,std::vector<const char*>ps,H h){Method*m=new Method{n,h,ty(ret),{},ty(t)};for(auto p:ps)m->params.push_back(ty(p));ty(t)->ms.push_back(m);} static void Fd(const char*t,const char*n,const char*ft,H h){ty(t)->fs.push_back(new Field{n,h,ty(ft)});}
#define L_ [](Obj*o,Arg*a,int n,Ret&r)
static int FR=1<<30,TI=0,LO=0; static Obj scene0,charr0; static bool world(){return FR>=TI+LO/2;} static bool ready_(Char*c){return FR>=TI+LO+c->id*12;}
static std::set<Field*>STATF; static int n_req=0,n_swapped=0,n_heel=0;
static const char*FLAT="Character/Test/flat_f.mesh"; static Obj* mkholder(const std::string&p){return new Obj{ty("via.render.MeshResourceHolder"),new std::string(p),0};}
static void build(int npc){
  auto SO="app.CharacterEditDefine.SwapObject"; auto IT="app.CharacterEditDefine.SwapPrepare.InstatiateType"; auto PT="app.PartSwapper.Parts";
  auto SF=[](const char*t,const char*n,H h){Fd(t,n,t,h);STATF.insert(ty(t)->fs.back());};
  SF(IT,"PantsLg",L_{N(r,20);});SF(IT,"PantsWl",L_{N(r,22);});SF(IT,"PantsLgSub",L_{N(r,21);});SF(IT,"PantsWlSub",L_{N(r,23);});SF(PT,"Pants",L_{N(r,64);});SF(PT,"Tops",L_{N(r,32);});
  M("app.PartSwapper","requestSwap","System.Void",{PT},L_{Char*c=cof(o);if(a[0].i==64&&!c->busy){n_req++;c->busy=true;c->t_swap=FR+3;}});
  M("app.PartSwapper","requestSwap(app.PartSwapper.Parts)","System.Void",{PT},L_{Char*c=cof(o);if(a[0].i==64&&!c->busy){n_req++;c->busy=true;c->t_swap=FR+3;}});
  M(SO,"swapMesh","System.Boolean",{"via.GameObject",IT},L_{B(r,true);}); M(SO,"get_Instance","via.GameObject",{},L_{O(r,&cof(o)->go2[1-cof(o)->cur]);}); M(SO,"get_Requester","app.PartSwapper",{},L_{O(r,&cof(o)->sw);});
  M(SO,"get_IsRequesterClone","System.Boolean",{},L_{B(r,false);}); M(SO,"get_Completed","System.Boolean",{},L_{B(r,false);}); M(SO,"get_Parts",IT,{},L_{N(r,20);}); M(SO,"get_PartSwapItem","app.SwapItem",{},L_{O(r,&cof(o)->item);});
  Fd(SO,"_Phase","System.Int32",L_{N(r,1);}); Fd(SO,"_MeshResource","via.render.MeshResourceHolder",L_{O(r,cof(o)->pend);}); Fd(SO,"_Mesh","via.render.Mesh",L_{O(r,&cof(o)->me2[1-cof(o)->cur]);}); Fd(SO,"_IsSkipRebinding","System.Boolean",L_{B(r,false);});
  M("app.CharacterManager","get_ManualPlayer","app.Character",{},L_{O(r,world()?&C[0]->ch:nullptr);});
  M("app.PawnManager","get_MainPawn","app.Pawn",{},L_{O(r,world()?&C[1]->pawn:nullptr);}); M("app.PawnManager","getPartyPawn(app.PawnManager.PawnID, System.Boolean)","app.Pawn",{"app.PawnManager.PawnID","System.Boolean"},L_{O(r,world()?&C[1+a[0].i]->pawn:nullptr);});
  M("app.PawnManager","get_PartyPawnList","app.PawnList",{},L_{O(r,&plist);}); M("app.PawnList","get_Count","System.Int32",{},L_{N(r,world()?3:0);}); M("app.PawnList","get_Item","app.Pawn",{"System.Int32"},L_{O(r,world()?&C[1+a[0].i]->pawn:nullptr);});
  M("app.Pawn","get_PawnID","app.PawnManager.PawnID",{},L_{N(r,cof(o)->id-1);}); M("app.Pawn","get_CachedCharacter","app.Character",{},L_{O(r,&cof(o)->ch);});
  M("app.GuiManager","get_IsLoadGui","System.Boolean",{},L_{B(r,FR>=TI&&FR<TI+LO);}); M("app.GuiManager","isPausedGUI","System.Boolean",{},L_{B(r,FR<TI);}); M("app.GuiManager","get_IsDispMenuMockup","System.Boolean",{},L_{B(r,false);}); Fd("app.GuiManager","RIM_PAUSE_TYPE","System.Int32",L_{N(r,33816576);});
  M("app.PauseManager","isPausedAny","System.Boolean",{},L_{B(r,false);}); Fd("app.PauseManager","CurrentPauseTypes","System.Int32",L_{N(r,0);}); M("app.DemoMediator","get_IsPlayingDemo","System.Boolean",{},L_{B(r,false);});
  M("app.Character","get_GameObject","via.GameObject",{},L_{O(r,&cof(o)->go);}); M("app.Character","get_HumanPartSwapper","app.PartSwapper",{},L_{O(r,&cof(o)->sw);}); M("app.Character","get_Valid","System.Boolean",{},L_{B(r,true);}); Fd("app.Character","CharacterID","app.CharacterID",L_{N(r,1000+cof(o)->id);});
  M("via.GameObject","get_Transform","via.Transform",{},L_{Char*c=cof(o);if(!c)O(r,&camtf);else O(r,o->idx>=100?&c->ctf[0]:o->idx<0?&c->tf:&c->ctf[o->idx]);}); M("via.GameObject","get_Name","System.String",{},L_{S(r,o->idx>=100?"PantsLg":o->idx<0?"ch100000_00":o->idx==5?"head":"body_part");});
  M("via.GameObject","getComponent(System.Type)","via.Component",{"System.Type"},L_{Char*c=cof(o);auto&t=*(std::string*)a[0].o->a;if(o->idx>=100){if(t=="via.render.Mesh")O(r,&c->me2[o->idx-100]);}else if(t=="via.physics.CharacterController")O(r,&c->ctrl);else if(t=="app.EyeProtrusionControl"&&o->idx==5)O(r,&c->eye);});
  M("via.Transform","get_GameObject","via.GameObject",{},L_{Char*c=cof(o);O(r,o->idx<0?&c->go:&c->cgo[o->idx]);}); M("via.Transform","get_Joints","via.Joint[]",{},L_{O(r,&cof(o)->ja);}); M("via.Transform","get_Child","via.Transform",{},L_{O(r,o->idx<0?&cof(o)->ctf[0]:nullptr);}); M("via.Transform","get_Next","via.Transform",{},L_{O(r,o->idx>=0&&o->idx+1<NC?&cof(o)->ctf[o->idx+1]:nullptr);});
  auto J="via.Joint"; M(J,"get_Name","System.String",{},L_{S(r,((Joint*)o)->name);}); M(J,"get_Parent",J,{},L_{O(r,((Joint*)o)->parent);});
  M(J,"get_Position","via.vec3",{},L_{r.k=R_VEC;wpos((Joint*)o,r.v);}); M(J,"set_Position","System.Void",{"via.vec3"},L_{Joint*j=(Joint*)o;Char*c=cof(o);for(int i=0;i<3;i++)j->lp[i]=a[0].v[i]-c->pos[i]-(j->idx?c->j[0].lp[i]+j->base[i]:0);});
  M(J,"get_LocalPosition","via.vec3",{},L_{V(r,((Joint*)o)->lp);}); M(J,"set_LocalPosition","System.Void",{"via.vec3"},L_{memcpy(((Joint*)o)->lp,a[0].v,12);}); M(J,"get_LocalScale","via.vec3",{},L_{V(r,((Joint*)o)->ls);}); M(J,"set_LocalScale","System.Void",{"via.vec3"},L_{memcpy(((Joint*)o)->ls,a[0].v,12);});
  M(J,"get_LocalRotation","via.Quaternion",{},L_{r.k=R_QUAT;memcpy(r.v,((Joint*)o)->lq,16);}); M(J,"set_LocalRotation","System.Void",{"via.Quaternion"},L_{memcpy(((Joint*)o)->lq,a[0].v,16);}); M(J,"get_Rotation","via.Quaternion",{},L_{r.k=R_QUAT;float q[4]={1,0,0,0};memcpy(r.v,q,16);});
  auto W="app.PartSwapper"; M(W,"get_Valid","System.Boolean",{},L_{B(r,true);}); for(auto n:{"get_BodySkinSwapItem","get_HeadMeshSwapItem","get_HeadSkinSwapItem"})M(W,n,"app.SwapItem",{},L_{O(r,&cof(o)->item);}); for(auto n:{"get_EquipmentBeingSwapping","get_PartBeingSwapping"})M(W,n,"System.Boolean",{},L_{B(r,cof(o)->busy);});
  Fd(W,"_PantsSwapItem","app.SwapItem",L_{O(r,&cof(o)->item);}); Fd(W,"_PantsLgMesh","via.render.Mesh",L_{O(r,&cof(o)->me2[cof(o)->cur]);}); Fd(W,"_PantsLgObj","via.GameObject",L_{O(r,&cof(o)->go2[cof(o)->cur]);}); Fd(W,"_PawnDataContext","app.PawnDataContext",L_{Char*c=cof(o);O(r,c->id>0&&c->id<4?&c->ctx:nullptr);});
  M("app.SwapItem","get_Gender","System.UInt32",{},L_{N(r,1910070090);}); M("app.SwapItem","get_LgMeshID","System.UInt32",{},L_{N(r,777);}); Fd("app.SwapItem","_PantsStyle","System.UInt32",L_{N(r,555);});
  M("via.render.Mesh","getMesh","via.render.MeshResourceHolder",{},L_{O(r,cof(o)->hold[o->idx>=100?o->idx-100:0]);}); M("via.render.Mesh","get_MeshReady","System.Boolean",{},L_{Char*c=cof(o);B(r,ready_(c)&&(o->idx<100||(o->idx-100==c->cur&&FR>=c->t_ready)));}); for(auto n:{"get_EditedMesh","get_SkinningMesh"})M("via.render.Mesh",n,"System.Boolean",{},L_{Char*c=cof(o);B(r,o->idx<100||(o->idx-100==c->cur&&FR>=c->t_ready));}); M("via.render.MeshResourceHolder","get_ResourcePath","System.String",{},L_{S(r,((std::string*)o->a)->c_str());});
  M("app.PawnDataContext","get_SearchId","System.String",{},L_{S(r,cof(o)->search.c_str());}); Fd("app.PawnDataContext","_SearchId","System.String",L_{S(r,cof(o)->search.c_str());}); M("app.PawnDataContext","get_Name","System.String",{},L_{S(r,"Pawn");});
  M("via.physics.CharacterController","get_Position","via.vec3",{},L_{V(r,cof(o)->pos);});
  auto E="app.EyeProtrusionControl"; M(E,"get_Enabled","System.Boolean",{},L_{B(r,true);}); M(E,"applyMaterialParams","System.Void",{},L_{}); Fd(E,"_HeadJoint",J,L_{O(r,&cof(o)->j[2]);}); Fd(E,"_LEyeJoint",J,L_{O(r,&cof(o)->j[3]);}); Fd(E,"_REyeJoint",J,L_{O(r,&cof(o)->j[4]);}); Fd(E,"_Mesh","via.render.Mesh",L_{O(r,&cof(o)->eyemesh);}); for(auto n:{"_LEyeGPosition","_REyeGPosition"})Fd(E,n,"app.MatParam",L_{O(r,&cof(o)->eyemat);}); M("app.MatParam","get_ValueF4","via.vec3",{},L_{float v[3]={0,0,0};V(r,v);});
  M("via.Scene","findComponents(System.Type)","app.Character[]",{"System.Type"},L_{O(r,FR<TI+LO?&charr0:&charr);}); M("via.Camera","get_GameObject","via.GameObject",{},L_{O(r,&camgo);}); M("via.Camera","get_WorldMatrix","via.mat4",{},L_{r.k=R_MAT;float m[16]={1,0,0,0, 0,1,0,0, 0,0,-1,0, 0,1.6f,-5,1};memcpy(r.v,m,64);});
  auto mk=[](Obj&o,const char*t,void*a,int idx=-1){o.t=ty(t);o.a=a;o.idx=idx;};
  mk(cm,"app.CharacterManager",0);mk(pm,"app.PawnManager",0);mk(gm,"app.GuiManager",0);mk(pam,"app.PauseManager",0);mk(dm,"app.DemoMediator",0);mk(scene,"via.Scene",0);mk(scene0,"via.Scene",0);mk(charr0,"app.Character[]",0);mk(plist,"app.PawnList",0);mk(charr,"app.Character[]",0);mk(cam,"via.Camera",0);mk(camgo,"via.GameObject",0);mk(camtf,"via.Transform",0);
  names={"root","Hip","Head_0","L_Eye","R_Eye","R_Leg_Knee","R_Leg_Ankle","R_Leg_Foot","R_Leg_Toes","L_Leg_Knee","L_Leg_Ankle","L_Leg_Foot","L_Leg_Toes"};while(names.size()<NJ)names.push_back("Bone_"+std::to_string(names.size()));
  for(int i=0;i<4+npc;i++){Char*c=new Char;C.push_back(c);c->id=i;c->search="PAWN"+std::to_string(10000000+i*37);c->pos[0]=(i%9)-4.f;c->pos[1]=0;c->pos[2]=i==0?0:(float)(i/3)*1.1f;
    mk(c->ch,"app.Character",c);mk(c->go,"via.GameObject",c);mk(c->tf,"via.Transform",c);mk(c->ja,"via.Joint[]",c);mk(c->sw,W,c);mk(c->item,"app.SwapItem",c);mk(c->mesh,"via.render.Mesh",c);for(int k=0;k<2;k++){mk(c->go2[k],"via.GameObject",c,100+k);mk(c->me2[k],"via.render.Mesh",c,100+k);c->hold[k]=mkholder(FLAT);}mk(c->so,"app.CharacterEditDefine.SwapObject",c);mk(c->lg,"via.GameObject",c);mk(c->ctrl,"via.physics.CharacterController",c);mk(c->ctx,"app.PawnDataContext",c);mk(c->pawn,"app.Pawn",c);mk(c->eye,E,c);mk(c->eyemesh,"via.render.Mesh",c);mk(c->eyemat,"app.MatParam",c);
    for(int k=0;k<NC;k++){mk(c->ctf[k],"via.Transform",c,k);mk(c->cgo[k],"via.GameObject",c,k);}
    for(int k=0;k<NJ;k++){Joint&j=c->j[k];mk(j,J,c,k);j.name=names[k].c_str();j.parent=k?&c->j[k==5||k==9?1:(k>=6&&k<=12)?k-1:0]:nullptr;j.base[1]=1.f;}
    for(int s:{5,9}){float y[4]={.5f,.1f,.05f,.02f},z[4]={0,0,.08f,.18f};for(int k=0;k<4;k++){c->j[s+k].base[1]=y[k];c->j[s+k].base[2]=z[k];}}}
}
static void animate(int f){for(Char*c:C){float t=f*.05f+c->id;c->j[0].lp[0]=0;c->j[0].lp[1]=.002f*sinf(t);c->j[0].lp[2]=0;for(int k:{6,7,8,10,11,12}){Joint&j=c->j[k];float h=.1f*sinf(t+k);j.lq[0]=cosf(h);j.lq[1]=sinf(h);j.lq[2]=j.lq[3]=0;j.lp[0]=j.lp[2]=0;j.lp[1]=.001f*sinf(t*2+k);for(float&s:j.ls)s=1;}}}
static uint64_t world_hash(){uint64_t h=1469598103934665603ull;for(Char*c:C)for(int k=0;k<13;k++){Joint&j=c->j[k];for(float x:{j.lp[0],j.lp[1],j.lp[2],j.lq[0],j.lq[1],j.lq[2],j.lq[3],j.ls[0],j.ls[1],j.ls[2]}){I q=llround(x*1e6);h=(h^(uint64_t)q)*1099511628211ull;}}return h;}


// ---- objects for the behaviour tests ----
static Obj testo,testo2; static int t_count,t_void; static float t_vec[4],t_quat[4]; static Obj*t_obj; static I t_int; static double t_num; static bool t_bool;
static void build_tests(){auto X="test.Object";
  M(X,"get_Bool","System.Boolean",{},L_{B(r,true);}); M(X,"get_Neg8","System.SByte",{},L_{N(r,-5);}); M(X,"get_Byte","System.Byte",{},L_{N(r,250);}); M(X,"get_Neg16","System.Int16",{},L_{N(r,-1234);}); M(X,"get_U16","System.UInt16",{},L_{N(r,65000);}); M(X,"get_Neg32","System.Int32",{},L_{N(r,-7);}); M(X,"get_U32","System.UInt32",{},L_{N(r,4000000000LL);}); M(X,"get_I64","System.Int64",{},L_{N(r,-9000000000000LL);}); M(X,"get_U64","System.UInt64",{},L_{N(r,-1);}); M(X,"get_Enum","test.Enum",{},L_{N(r,-3);});
  M(X,"get_Single","System.Single",{},L_{r.k=R_NUM;r.n=1.25;}); M(X,"get_Double","System.Double",{},L_{r.k=R_NUM;r.n=0.1;}); M(X,"get_Text","System.String",{},L_{S(r,"h\xC3\xA9llo \xE4\xB8\x96 \xF0\x9F\x98\x80");}); M(X,"get_Empty","System.String",{},L_{S(r,"");}); M(X,"get_NullText","System.String",{},L_{r.k=R_STR;}); M(X,"get_LongText","System.String",{},L_{static std::string s(300,'x');S(r,s.c_str());});
  M(X,"get_Vec","via.vec3",{},L_{r.k=R_VEC;float v[3]={1.5f,-2.5f,3.25f};memcpy(r.v,v,12);}); M(X,"get_Quat","via.Quaternion",{},L_{r.k=R_QUAT;float v[4]={.1f,.2f,.3f,.4f};memcpy(r.v,v,16);}); M(X,"get_Self",X,{},L_{O(r,o);}); M(X,"get_Null",X,{},L_{}); M(X,"get_Struct","test.Struct",{},L_{}); M(X,"get_Matrix","via.mat4",{},L_{r.k=R_MAT;for(int i=0;i<16;i++)r.v[i]=(float)i;}); M(X,"get_Joints","via.Joint[]",{},L_{O(r,&C[0]->ja);}); M(X,"get_Transform","via.Transform",{},L_{O(r,&C[0]->tf);});
  M(X,"get_Changing","System.Int32",{},L_{N(r,++t_count);}); M(X,"get_Throws","System.Int32",{},L_{r.k=R_THROW;}); M(X,"doThrow","System.Void",{},L_{r.k=R_THROW;}); M(X,"count","System.Int32",{},L_{N(r,++t_count);}); M(X,"countVoid","System.Void",{},L_{t_void++;}); M(X,"get_Item","System.Int32",{"System.Int32"},L_{N(r,a[0].i*10);}); M(X,"find(System.Int32, System.Boolean, System.Int32, System.Int32)","System.Int64",{"System.Int32","System.Boolean","System.Int32","System.Int32"},L_{N(r,a[0].i*1000+a[1].i*100+a[2].i*10+a[3].i);});
  M(X,"get_Fresh","test.Fresh",{},L_{t_count++;O(r,new Obj{ty("test.Fresh")});}); M(X,"seven","System.Int32",{"System.Int32","System.Int32","System.Int32","System.Int32","System.Int32","System.Int32","System.Int32"},L_{N(r,a[6].i);});
  M(X,"setVec","System.Void",{"via.vec3"},L_{memcpy(t_vec,a[0].v,12);}); M(X,"setQuat","System.Void",{"via.Quaternion"},L_{memcpy(t_quat,a[0].v,16);}); M(X,"setObj","System.Void",{X},L_{t_obj=a[0].o;}); M(X,"setInt","System.Void",{"System.Int32"},L_{t_int=a[0].i;}); M(X,"setNum","System.Void",{"System.Double"},L_{t_num=a[0].n;}); M(X,"setBool","System.Void",{"System.Boolean"},L_{t_bool=a[0].i!=0;}); M(X,"len","System.Int32",{"System.String"},L_{N(r,((StrObj*)a[0].o)->len);});
  M(X,"release","System.Int32",{},L_{N(r,99);}); M(X,"make","System.Int32",{},L_{N(r,o?1:77);}); T[X]->ms.back()->stat=true;
  Fd(X,"_Int","System.Int32",L_{N(r,-42);}); Fd(X,"_Single","System.Single",L_{r.k=R_NUM;r.n=2.5;}); Fd(X,"_Text","System.String",L_{S(r,"field");}); Fd(X,"_Self",X,L_{O(r,o);}); Fd(X,"_Null",X,L_{}); Fd(X,"_Vec","via.vec3",L_{r.k=R_VEC;r.v[0]=9;}); Fd(X,"call","System.Int32",L_{N(r,1);}); Fd(X,"get_address","System.Int32",L_{N(r,2);}); Fd(X,"_Changing","System.Int32",L_{N(r,++t_count);}); Fd(X,"_Bool","System.Boolean",L_{B(r,true);});
  M("System.String","get_Length","System.Int32",{},L_{N(r,((StrObj*)o)->len);}); Fd("System.String","_stringLength","System.Int32",L_{N(r,((StrObj*)o)->len);});
  testo.t=testo2.t=ty(X);}

// ---- bindings ----
static std::unordered_map<std::string,int>uset,uarr;
static Obj* freed();static Obj* self(LS*L){if(!is_obj(L,1)){err(L,"nil object");}Obj*o=*(Obj**)lua_touserdata(L,1);if(o==freed())err(L,"fault");return o;}
static int u_addr0(LS*L){if(!is_obj(L,1))return err(L,"nil object");lua_pushinteger(L,(I)*(Obj**)lua_touserdata(L,1));return 1;}
static int u_addr(LS*L){lua_pushinteger(L,(I)self(L));return 1;}
static void push_static(LS*L,const char*mt,const void*p){if(!p){lua_pushnil(L);return;}lua_rawgetp(L,REG,&k_ut);if(lua_getfield(L,-1,mt)==TNIL){pop(L,1);lua_createtable(L,0,0);lua_createtable(L,0,1);lua_pushstring(L,"v");lua_setfield(L,-2,"__mode");lua_setmetatable(L,-2);lua_pushvalue(L,-1);lua_setfield(L,-3,mt);}lua_remove(L,-2);
  if(!NEWREF){Ref a(L);a.push();Ref b(a);(void)b;}
  if(lua_rawgeti(L,-1,(I)p)!=TNIL){lua_remove(L,-2);return;}pop(L,1);*(const void**)lua_newuserdatauv(L,8,1)=p;lua_getfield(L,REG,mt);lua_setmetatable(L,-2);lua_pushvalue(L,-1);lua_rawseti(L,-3,(I)p);lua_remove(L,-2);}
static int u_td(LS*L){push_static(L,MT,self(L)->t);return 1;}
static int asize(Obj*o){if(o==&charr0)return 0;return o==&charr?(int)C.size():NJ;}
static int u_size(LS*L){Obj*o=self(L);work();lua_pushinteger(L,asize(o));return 1;}
static Obj* elem(Obj*o,I i){work();work();if(o==&charr)return i>=0&&i<(I)C.size()?&C[i]->ch:nullptr;return i>=0&&i<NJ?&cof(o)->j[i]:nullptr;}
static int u_elem(LS*L){push_obj(L,elem(self(L),lua_tointegerx(L,2,0)));return 1;}
static int u_elems(LS*L){Obj*o=self(L);int n=asize(o);lua_createtable(L,n,0);for(int i=0;i<n;i++){push_obj(L,elem(o,i));lua_rawseti(L,-2,i+1);}return 1;}
static int u_pos(LS*L){Obj*o=self(L);work();float v[3]={0,1.6f,-5};if(o->a)memcpy(v,cof(o)->pos,12);push_ud(L,MV,v,3);return 1;}
static int m_call(LS*L){Method*m=*(Method**)lua_touserdata(L,1);bool bad=false;int res;{lua_pushvalue(L,2);Ref o(L);res=call_direct(L,o,m,3,bad);}if(bad)return err(L,"lua: error: Invoke threw an exception");return res;}
template<bool ARR> static int obj_index(LS*L){n_idx++;auto&U=ARR?uarr:uset;if(ARR&&lua_type(L,2)==TNUM){push_obj(L,elem(self(L),lua_tointegerx(L,2,0)));return 1;}if(lua_type(L,2)!=TSTR){lua_pushnil(L);return 1;}size_t n;const char*k=lua_tolstring(L,2,&n);auto i=U.find(std::string(k,n));if(i!=U.end()){lua_rawgeti(L,REG,i->second);return 1;}
  Obj*o=self(L);if(Field*f=get_field(o->t,k)){Ret r;f->h(o,nullptr,0,r);parse_data(L,r,f->type);return 1;}push_static(L,MMD,get_method(o->t,k));return 1;}
static std::unordered_map<std::string,int>vkeys{{"x",0},{"y",1},{"z",2},{"w",3}};
static int v_index(LS*L){size_t n;const char*k=lua_tolstring(L,2,&n);if(!k)return err(L,"bad key");std::string key(k,n);int cnt=(int)lua_tointegerx(L,UPV(1),0);auto i=vkeys.find(key);if(i==vkeys.end()||i->second>=(cnt&7)){if(key=="length"){lua_pushvalue(L,UPV(2));return 1;}lua_pushnil(L);return 1;}const float*v=vp(L,1);is_mt(L,1,cnt==3?MV:MQ);int x=i->second;lua_pushnumber(L,v[x]);return 1;}
static int v_len(LS*L){const float*v=vp(L,1);lua_pushnumber(L,sqrtf(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]));return 1;}
static int mat_index(LS*L){I i=lua_tointegerx(L,2,0);push_ud(L,MV4,vp(L,1)+i*4,4);return 1;}
static int v_new(LS*L){int n=(int)lua_tointegerx(L,UPV(1),0);float v[4];int c=n&7;if(lua_gettop(L)!=c)return err(L,"sol: no matching constructor");for(int i=0;i<c;i++)v[i]=(float)lua_tonumberx(L,i+1,0);if(n==12){float w=v[0];v[0]=v[1];v[1]=v[2];v[2]=v[3];v[3]=w;}push_ud(L,n==2?MV2:n==3?MV:n==4?MV4:MQ,v,c);return 1;}   // glm stores a quaternion as x, y, z, w
#define SELF(T) (*(T**)lua_touserdata(L,1))
static int td_full(LS*L){std::string s=full_name(SELF(Type));lua_pushlstring(L,s.data(),s.size());return 1;} static int td_method(LS*L){push_static(L,MMD,get_method(SELF(Type),lua_tostring(L,2)));return 1;} static int td_field(LS*L){push_static(L,MF,get_field(SELF(Type),lua_tostring(L,2)));return 1;}
static int td_methods(LS*L){Type*t=SELF(Type);lua_createtable(L,0,0);int i=1;for(auto m:t->ms){push_static(L,MMD,m);lua_rawseti(L,-2,i++);}return 1;} static int td_fields(LS*L){Type*t=SELF(Type);lua_createtable(L,0,0);int i=1;for(auto m:t->fs){push_static(L,MF,m);lua_rawseti(L,-2,i++);}return 1;}
static int md_name(LS*L){lua_pushstring(L,SELF(Method)->name.c_str());return 1;} static int md_ret(LS*L){push_static(L,MT,SELF(Method)->ret);return 1;} static int md_static(LS*L){lua_pushboolean(L,SELF(Method)->stat);return 1;} static int md_np(LS*L){lua_pushinteger(L,(I)SELF(Method)->params.size());return 1;} static int md_ps(LS*L){lua_createtable(L,0,0);int i=1;for(auto p:SELF(Method)->params){push_static(L,MT,p);lua_rawseti(L,-2,i++);}return 1;}
static int fd_name(LS*L){lua_pushstring(L,SELF(Field)->name.c_str());return 1;} static int fd_type(LS*L){push_static(L,MT,SELF(Field)->type);return 1;} static int fd_data(LS*L){n_field++;Field*f=SELF(Field);if(!is_obj(L,2)){if(STATF.count(f)){Ret r;f->h(nullptr,0,0,r);parse_data(L,r,f->type);}else lua_pushnil(L);return 1;}Obj*o=*(Obj**)lua_touserdata(L,2);if(o==freed())return err(L,"fault");Ret r;f->h(o,0,0,r);parse_data(L,r,f->type);return 1;}
static int def_index(LS*L){lua_pushvalue(L,2);lua_rawget(L,UPV(1));return 1;}
static int s_find(LS*L){auto i=T.find(lua_tostring(L,1));push_static(L,MT,i==T.end()?nullptr:i->second);return 1;}
static int s_typeof(LS*L){const char*n=lua_tostring(L,1);auto&o=typeobj[n];if(!o)o=new Obj{ty("System.RuntimeType"),new std::string(n),0};push_obj(L,o);return 1;}
static Obj* single(const char*n){static std::map<std::string,Obj*>g{{"app.CharacterManager",&cm},{"app.PawnManager",&pm},{"app.GuiManager",&gm},{"app.PauseManager",&pam},{"app.DemoMediator",&dm},{"test.One",&testo},{"test.Two",&testo2}};auto i=g.find(n);return i==g.end()?nullptr:i->second;}
static int s_single(LS*L){work();const char*n=lua_tostring(L,1);push_obj(L,getenv("LATE")&&FR<TI&&strncmp(n,"app.",4)==0?nullptr:single(n));return 1;} static int s_cam(LS*L){push_obj(L,&cam);return 1;} static int s_native(LS*L){lua_pushinteger(L,1);return 1;} static int s_scene(LS*L){push_obj(L,FR<TI?&scene0:&scene);return 1;}
// An object whose memory the game has given back: any access faults. The model of REFramework reports that as a Lua error.
static Obj* freed(){static Obj*p=nullptr;if(!p){
#ifdef _WIN32
  p=(Obj*)VirtualAlloc(nullptr,4096,MEM_RESERVE,PAGE_NOACCESS);
#else
  p=(Obj*)mmap(nullptr,4096,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
#endif
  }return p;}
static int s_freed(LS*L){lua_getglobal(L,"_sol_lua_push_objects");if(lua_rawgeti(L,-1,(I)freed())!=TNIL)return 1;*(Obj**)lua_newuserdatauv(L,8,1)=freed();lua_getfield(L,REG,MO);lua_setmetatable(L,-2);lua_pushvalue(L,-1);lua_rawseti(L,-4,(I)freed());return 1;}
static bool managed(void*p){return p&&Tset.count(*(void**)p);}
static int s_tomo(LS*L){if(lua_islightuserdata(L,1)){push_obj(L,(Obj*)lua_touserdata(L,1));return 1;}if(is_obj(L,1)){lua_settop(L,1);return 1;}if(lua_isinteger(L,1)){push_obj(L,(Obj*)lua_tointeger(L,1));return 1;}lua_pushnil(L);return 1;} static int s_mstr(LS*L){push_obj(L,mstr(lua_tostring(L,1)));return 1;}
static int s_state(LS*L){char b[400];snprintf(b,400,"void=%d count=%d vec=%g,%g,%g,%g quat=%g,%g,%g,%g obj=%d int=%lld num=%g bool=%d",t_void,t_count,t_vec[0],t_vec[1],t_vec[2],t_vec[3],t_quat[0],t_quat[1],t_quat[2],t_quat[3],t_obj==&testo?1:t_obj==&testo2?2:0,(long long)t_int,t_num,t_bool);lua_pushstring(L,b);return 1;}
static int s_reset(LS*L){t_count=t_void=0;t_int=0;t_num=0;t_obj=nullptr;t_bool=false;return 0;}

// ---- plugin API ----
static bool LOG; static std::vector<REFLuaStateCreatedCb>cb_new,cb_del; static std::vector<REFOnPresentCb>cb_pres;
static void a_log(const char*f,...){if(!LOG)return;va_list ap;va_start(ap,f);vprintf(f,ap);va_end(ap);putchar('\n');}
#define TY(h) ((Type*)(h))
#define ME(h) ((Method*)(h))
#define FI(h) ((Field*)(h))
static REFrameworkTDBTypeDefinition a_td; static REFrameworkTDBMethod a_m; static REFrameworkTDBField a_f; static REFrameworkTDB a_tdb; static REFrameworkManagedObject a_mo; static REFrameworkSDKFunctions a_fn; static REFrameworkPluginFunctions a_pf; static REFrameworkSDKData a_sdk; static REFrameworkPluginVersion a_ver; static REFrameworkPluginInitializeParam a_param;
static void store(const Ret&r,Type*t,uint8_t*out,bool method){switch(r.k){case R_BOOL:*out=r.b;break;case R_INT:memcpy(out,&r.i,8);break;case R_NUM:if(!method&&t->full=="System.Single"){float f=(float)r.n;memcpy(out,&f,4);}else memcpy(out,&r.n,8);break;case R_STR:{Obj*o=r.s?mstr(r.s):nullptr;memcpy(out,&o,8);break;}case R_VEC:memcpy(out,r.v,12);break;case R_QUAT:memcpy(out,r.v,16);break;case R_MAT:memcpy(out,r.v,64);break;case R_OBJ:memcpy(out,&r.o,8);break;default:break;}}
static void api_setup(){
  a_td.get_full_name=[](REFrameworkTypeDefinitionHandle h,char*out,unsigned sz,unsigned*len)->REFrameworkResult{std::string s=full_name(TY(h));if(s.size()>=sz)return REFRAMEWORK_ERROR_OUT_TOO_SMALL;memcpy(out,s.c_str(),s.size()+1);if(len)*len=(unsigned)s.size();return 0;};
  a_td.is_enum=[](REFrameworkTypeDefinitionHandle h){return TY(h)->under!=nullptr;};a_td.is_valuetype=[](REFrameworkTypeDefinitionHandle h){return TY(h)->vt;};a_td.get_underlying_type=[](REFrameworkTypeDefinitionHandle h){return(REFrameworkTypeDefinitionHandle)TY(h)->under;};a_td.get_vm_obj_type=[](REFrameworkTypeDefinitionHandle h){return(REFrameworkVMObjType)TY(h)->vm;};
  a_td.find_method=[](REFrameworkTypeDefinitionHandle h,const char*n){return(REFrameworkMethodHandle)get_method(TY(h),n);};a_td.find_field=[](REFrameworkTypeDefinitionHandle h,const char*n){return(REFrameworkFieldHandle)get_field(TY(h),n);};a_td.get_num_fields=[](REFrameworkTypeDefinitionHandle h){return(unsigned)TY(h)->fs.size();};
  a_td.get_fields=[](REFrameworkTypeDefinitionHandle h,REFrameworkFieldHandle*o,unsigned sz,unsigned*c)->REFrameworkResult{auto&f=TY(h)->fs;if(f.size()*8>sz)return 1;for(size_t i=0;i<f.size();i++)o[i]=(REFrameworkFieldHandle)f[i];if(c)*c=(unsigned)f.size();return 0;};
  a_m.invoke=[](REFrameworkMethodHandle h,void*self,void**in,unsigned sz,void*out,unsigned osz)->REFrameworkResult{Method*m=ME(h);if(osz<129)return 1;if(m->params.size()!=sz/8)return REFRAMEWORK_ERROR_IN_ARGS_SIZE_MISMATCH;Arg a[8];for(unsigned i=0;i<sz/8;i++){a[i]={};a[i].i=(I)in[i];memcpy(&a[i].n,&in[i],8);a[i].v=(float*)in[i];a[i].o=(Obj*)in[i];}Ret r;work();m->h((Obj*)self,a,(int)(sz/8),r);if(r.k==R_THROW)return REFRAMEWORK_ERROR_EXCEPTION;store(r,m->ret,(uint8_t*)out,true);return 0;};
  a_m.get_name=[](REFrameworkMethodHandle h){return ME(h)->name.c_str();};a_m.get_num_params=[](REFrameworkMethodHandle h){return(unsigned)ME(h)->params.size();};a_m.get_return_type=[](REFrameworkMethodHandle h){return(REFrameworkTypeDefinitionHandle)ME(h)->ret;};a_m.is_static=[](REFrameworkMethodHandle h){return ME(h)->stat;};a_m.get_declaring_type=[](REFrameworkMethodHandle h){return(REFrameworkTypeDefinitionHandle)ME(h)->decl;};
  a_m.get_params=[](REFrameworkMethodHandle h,REFrameworkMethodParameter*o,unsigned sz,unsigned*c)->REFrameworkResult{auto&p=ME(h)->params;if(p.empty())return 0;if(p.size()*sizeof(*o)>sz)return 1;for(size_t i=0;i<p.size();i++){o[i].name="p";o[i].t=(REFrameworkTypeDefinitionHandle)p[i];}if(c)*c=(unsigned)p.size();return 0;};
  if(NEWREF)a_m.get_param_modifiers=[](REFrameworkMethodHandle h,unsigned char*o,unsigned sz,unsigned*c)->REFrameworkResult{auto n=ME(h)->params.size();if(n>sz)return 1;memset(o,0,n);if(c)*c=(unsigned)n;return 0;};
  a_f.get_name=[](REFrameworkFieldHandle h){return FI(h)->name.c_str();};a_f.get_type=[](REFrameworkFieldHandle h){return(REFrameworkTypeDefinitionHandle)FI(h)->type;};a_f.is_static=[](REFrameworkFieldHandle){return false;};a_f.is_literal=[](REFrameworkFieldHandle){return false;};
  a_f.get_data_raw=[](REFrameworkFieldHandle h,void*o,bool)->void*{static uint8_t buf[128];memset(buf,0,sizeof buf);Ret r;FI(h)->h((Obj*)o,nullptr,0,r);store(r,FI(h)->type,buf,false);return buf;};
  a_tdb.find_type=[](REFrameworkTDBHandle,const char*n){auto i=T.find(n);return(REFrameworkTypeDefinitionHandle)(i==T.end()?nullptr:i->second);};a_fn.get_tdb=[](){return(REFrameworkTDBHandle)1;};
  a_mo.get_type_definition=[](REFrameworkManagedObjectHandle o){return(REFrameworkTypeDefinitionHandle)((Obj*)o)->t;};a_mo.is_managed_object=[](void*p){return managed(p);};a_mo.get_vm_obj_type=[](REFrameworkManagedObjectHandle o){return(unsigned)((Obj*)o)->t->vm;};
  a_pf.on_lua_state_created=[](REFLuaStateCreatedCb c){cb_new.push_back(c);return true;};a_pf.on_lua_state_destroyed=[](REFLuaStateDestroyedCb c){cb_del.push_back(c);return true;};a_pf.on_present=[](REFOnPresentCb c){cb_pres.push_back(c);return true;};a_pf.log_info=a_log;a_pf.log_warn=a_log;a_pf.log_error=a_log;
  a_sdk.functions=&a_fn;a_sdk.tdb=&a_tdb;a_sdk.type_definition=&a_td;a_sdk.method=&a_m;a_sdk.field=&a_f;a_sdk.managed_object=&a_mo;a_ver={1,NEWREF?17:15,0,"DD2"};a_param.version=&a_ver;a_param.functions=&a_pf;a_param.sdk=&a_sdk;}
static void load_plugin(const char*f){REFPluginInitializeFn init;REFPluginRequiredVersionFn ver;
#ifdef _WIN32
  HMODULE h=LoadLibraryA(f);if(!h){printf("cannot load %s: %lu\n",f,GetLastError());exit(2);}init=(REFPluginInitializeFn)(void*)GetProcAddress(h,"reframework_plugin_initialize");ver=(REFPluginRequiredVersionFn)(void*)GetProcAddress(h,"reframework_plugin_required_version");
#else
  void*h=dlopen(f,RTLD_NOW|RTLD_LOCAL);if(!h){printf("cannot load: %s\n",dlerror());exit(2);}init=(REFPluginInitializeFn)dlsym(h,"reframework_plugin_initialize");ver=(REFPluginRequiredVersionFn)dlsym(h,"reframework_plugin_required_version");
#endif
  REFrameworkPluginVersion v{};ver(&v);if(v.major!=a_ver.major||v.minor>a_ver.minor){printf("plugin refused: needs %d.%d, have %d.%d\n",v.major,v.minor,a_ver.major,a_ver.minor);exit(2);}if(!init(&a_param)){printf("plugin init failed\n");exit(2);}}

static void reg(LS*L,const char*n,CF f){lua_pushcclosure(L,f,0);lua_setfield(L,-2,n);}
// Like sol2: without variables, __index is the metatable itself. FNINDEX=1 tests the other form, a function.
static void defs(LS*L,const char*mt,std::vector<std::pair<const char*,CF>>fs,CF call){luaL_newmetatable(L,mt);if(!getenv("FNINDEX")){for(auto&p:fs)reg(L,p.first,p.second);lua_pushvalue(L,-1);lua_setfield(L,-2,"__index");if(call)reg(L,"__call",call);pop(L,1);return;}lua_createtable(L,0,8);for(auto&p:fs)reg(L,p.first,p.second);lua_pushcclosure(L,def_index,1);lua_setfield(L,-2,"__index");if(call)reg(L,"__call",call);pop(L,1);}
static void run(LS*L,int n,int r){if(lua_pcallk(L,n,r,0,0,0)){printf("LUA ERROR %s\n",lua_tolstring(L,-1,0));exit(1);}}
static void fire(LS*L,const char*k){lua_getglobal(L,"fire");lua_pushstring(L,k);run(L,1,0);}
static void file(LS*L,const char*f){if(luaL_loadfilex(L,f,0)){puts(lua_tolstring(L,-1,0));exit(1);}run(L,0,0);}
static int h_pre=LUA_NOREF,h_post=LUA_NOREF,h_st=LUA_NOREF;
static void swap_api(LS*L){
  h_pre=h_post=h_st=LUA_NOREF;luaL_newmetatable(L,"RES");lua_newtable(L);
  reg(L,"add_ref",[](LS*L)->int{lua_settop(L,1);return 1;});reg(L,"release",[](LS*)->int{return 0;});reg(L,"get_address",[](LS*L)->int{lua_pushinteger(L,(I)*(void**)lua_touserdata(L,1));return 1;});
  reg(L,"create_holder",[](LS*L)->int{push_obj(L,mkholder(**(std::string**)lua_touserdata(L,1)));return 1;});lua_setfield(L,-2,"__index");lua_pop(L,1);
  lua_getglobal(L,"sdk");
  reg(L,"create_resource",[](LS*L)->int{std::string**u=(std::string**)lua_newuserdatauv(L,sizeof(void*),0);*u=new std::string(lua_tostring(L,2));luaL_getmetatable(L,"RES");lua_setmetatable(L,-2);return 1;});
  reg(L,"to_int64",[](LS*L)->int{if(lua_islightuserdata(L,1))lua_pushinteger(L,(I)lua_touserdata(L,1));else lua_settop(L,1);return 1;});
  reg(L,"hook",[](LS*L)->int{Method*m=*(Method**)lua_touserdata(L,1);if(m&&m->name=="swapMesh"){lua_pushvalue(L,2);h_pre=luaL_ref(L,REG);lua_pushvalue(L,3);h_post=luaL_ref(L,REG);}return 0;});
  lua_pop(L,1);lua_newtable(L);reg(L,"get_hook_storage",[](LS*L)->int{lua_rawgeti(L,REG,h_st);return 1;});lua_setglobal(L,"thread");}
static void engine_swaps(LS*L){for(Char*c:C){if(c->busy&&FR==c->t_swap){c->pend=mkholder(FLAT);
    if(h_pre!=LUA_NOREF){lua_newtable(L);h_st=luaL_ref(L,REG);lua_rawgeti(L,REG,h_pre);lua_newtable(L);for(int i=1;i<=4;i++){lua_pushlightuserdata(L,i==2?(void*)&c->so:(void*)(I)(4096*i));lua_rawseti(L,-2,i);}
      if(lua_pcall(L,1,1,0)){printf("HOOK ERROR %s\n",lua_tostring(L,-1));}lua_pop(L,1);lua_rawgeti(L,REG,h_post);lua_pushlightuserdata(L,(void*)1);if(lua_pcall(L,1,1,0))printf("HOOK ERROR %s\n",lua_tostring(L,-1));lua_pop(L,1);luaL_unref(L,REG,h_st);}
    n_swapped++;int k=1-c->cur;c->hold[k]=c->pend;c->cur=k;c->t_ready=FR+4;}
  if(c->busy&&FR>=c->t_swap+4)c->busy=false;}
  n_heel=0;for(Char*c:C)n_heel+=*(std::string*)c->hold[c->cur]->a!=FLAT;}
static LS* make_state(const char*env){LS*L=luaL_newstate();luaL_openlibs(L);lua_gc(L,LUA_GCGEN,1,100);if(!getenv("LUAGC"))lua_gc(L,LUA_GCSTOP);uset.clear();uarr.clear();
  (void)luaL_loadstring(L,"_sol_lua_push_objects=setmetatable({}, {__mode='v'}) _sol_lua_push_ref_counts={}");run(L,0,0);lua_getglobal(L,"_sol_lua_push_objects");lua_rawsetp(L,REG,&k_objs);lua_getglobal(L,"_sol_lua_push_ref_counts");lua_rawsetp(L,REG,&k_refs);lua_createtable(L,0,0);lua_rawsetp(L,REG,&k_ut);
  for(auto m:{MO,MTR,MAR}){luaL_newmetatable(L,m);if(!NEWREF)reg(L,"__gc",obj_gc);reg(L,"__index",m==MAR?obj_index<true>:obj_index<false>);pop(L,1);}luaL_newmetatable(L,MVT);pop(L,1);
  auto uf=[&](const char*n,CF f,int w){lua_pushcclosure(L,f,0);int r=luaL_ref(L,REG);if(w&1)uset[n]=r;if(w&2)uarr[n]=r;};uf("call",slow_call,3);uf("get_field",slow_field,3);uf("get_address",u_addr0,3);uf("get_type_definition",u_td,3);uf("get_size",u_size,2);uf("get_element",u_elem,2);uf("get_elements",u_elems,2);uf("get_position",u_pos,1);uf("release",[](LS*)->int{return 0;},3);uf("add_ref",[](LS*L)->int{lua_settop(L,1);return 1;},3);
  uf("set_field",[](LS*L)->int{Obj*o=self(L);const char*n=lua_tostring(L,2);if(o->t==ty("app.CharacterEditDefine.SwapObject")&&!strcmp(n,"_MeshResource"))cof(o)->pend=*(Obj**)lua_touserdata(L,3);return 0;},3);
  for(auto p:std::vector<std::pair<const char*,int>>{{MV,3},{MV4,4},{MQ,12},{MV2,2}}){luaL_newmetatable(L,p.first);lua_pushinteger(L,p.second);lua_pushcclosure(L,v_len,0);lua_pushcclosure(L,v_index,2);lua_setfield(L,-2,"__index");pop(L,1);}luaL_newmetatable(L,MM);reg(L,"__index",mat_index);pop(L,1);
  defs(L,MT,{{"get_full_name",td_full},{"get_name",td_full},{"get_method",td_method},{"get_field",td_field},{"get_methods",td_methods},{"get_fields",td_fields}},nullptr);defs(L,MMD,{{"get_name",md_name},{"get_return_type",md_ret},{"is_static",md_static},{"get_num_params",md_np},{"get_param_types",md_ps},{"call",m_call}},m_call);defs(L,MF,{{"get_name",fd_name},{"get_type",fd_type},{"get_data",fd_data}},nullptr);
  for(auto p:std::vector<std::pair<const char*,int>>{{"Vector2f",2},{"Vector3f",3},{"Vector4f",4},{"Quaternion",12}}){lua_createtable(L,0,1);lua_pushinteger(L,p.second);lua_pushcclosure(L,v_new,1);lua_setfield(L,-2,"new");lua_setglobal(L,p.first);}
  lua_createtable(L,0,12);for(auto p:std::vector<std::pair<const char*,CF>>{{"find_type_definition",s_find},{"typeof",s_typeof},{"get_managed_singleton",s_single},{"get_native_singleton",s_native},{"get_primary_camera",s_cam},{"call_native_func",s_scene},{"to_managed_object",s_tomo},{"create_managed_string",s_mstr},{"test_state",s_state},{"test_reset",s_reset},{"test_freed",s_freed}})reg(L,p.first,p.second);lua_setglobal(L,"sdk");
  lua_pushcfunction(L,[](LS*L)->int{(*(float**)lua_touserdata(L,1))[lua_tointeger(L,2)-1]=(float)lua_tonumber(L,3);return 0;});lua_setglobal(L,"__vset");
  file(L,env);swap_api(L);for(auto c:cb_new)c(L);return L;}
int main(int ac,char**av){setvbuf(stdout,nullptr,_IOLBF,1024);if(ac<4){puts("host <env.lua> <extra characters> <frames> <mods...>");return 2;}int npc=atoi(av[2]),frames=atoi(av[3]);if(getenv("GAME"))GAME=atoi(getenv("GAME"));NEWREF=getenv("NEWREF")!=nullptr;if(getenv("TITLE")){TI=atoi(getenv("TITLE"));LO=atoi(getenv("LOADT"));FR=0;}LOG=getenv("LOG")!=nullptr;build(npc);build_tests();ty("System.Array");api_setup();if(getenv("BOOST"))load_plugin(getenv("BOOST"));if(getenv("BOOST2"))load_plugin(getenv("BOOST2"));
  LS*L=make_state(av[1]);if(getenv("RESET")){for(int i=0;i<atoi(getenv("RESET"));i++){for(auto c:cb_del)c(L);lua_close(L);L=make_state(av[1]);}}
  for(int i=4;i<ac;i++)file(L,av[i]);
  int warm=frames?(getenv("WARM")?atoi(getenv("WARM")):300+npc*4):0;double tot=0,gc=0;uint64_t H=0,h0=0;long bad=0,posed=0;uint64_t c0=0,e0=0,w0=0;
  for(int f=0;f<warm+frames;f++){if(TI)FR=f;if(getenv("TRACE")&&f%300==0){int n=0;for(Char*c:C)n+=c->j[0].lp[1]>.03f;printf("frame %d posed %d of %d, heel models %d, swap requests %d\n",f,n,(int)C.size(),n_heel,n_req);}double t0=now();fire(L,"pre:UpdateBehavior");double t1=now();if(f>warm)bad+=world_hash()!=h0;animate(f);engine_swaps(L);h0=world_hash();double t2=now();fire(L,"pre:LockScene");double t3=now();if(f>=warm){for(Char*c:C)posed+=c->j[0].lp[1]>.03f;H=H*31+world_hash();}double t4=now();fire(L,"frame");double t5=now();if(!getenv("LUAGC")){lua_gc(L,LUA_GCSTOP);lua_gc(L,LUA_GCSTEP,1);}double t6=now();for(auto c:cb_pres)c();if(f==warm-1&&getenv("DBG"))fire(L,"ui");
    if(f==warm){c0=n_call;e0=n_engine;w0=n_wrap;}if(f>=warm){tot+=(t1-t0)+(t3-t2)+(t5-t4)+(t6-t5);gc+=t6-t5;}}
  if(frames){double d=std::max(1,frames-1);printf("%s ref=%s chars=%d posed=%.1f mean %.3f ms gc %.3f | per frame: engine %.0f wrappers %.1f | hash %016llx restore_bad %ld\n",getenv("BOOST")?"boost":"plain",NEWREF?"latest":"yours",(int)C.size(),posed/(double)frames,tot/frames,gc/frames,(n_engine-e0)/d,(n_wrap-w0)/d,(unsigned long long)H,bad);}
  if(getenv("STATUS"))fire(L,"status");for(auto c:cb_del)c(L);lua_close(L);if(getenv("STATUS"))puts("closed cleanly");return 0;}
