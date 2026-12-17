#include "MiniCliSchema.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// Fixed-size capture stream used by the automatic compact QUERY formatter.
// No heap allocation: suitable for Arduino/ESP32/Teensy targets.
class MiniCliCaptureStream : public Stream {
public:
  MiniCliCaptureStream(char* buffer,size_t capacity):buf_(buffer),cap_(capacity){ clear(); }
  void clear(){ len_=0;overflow_=false;if(cap_)buf_[0]=0; }
  size_t write(uint8_t c) override {
    if(cap_ && len_+1<cap_){buf_[len_++]=(char)c;buf_[len_]=0;}
    else overflow_=true;
    return 1;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  const char* c_str() const { return cap_?buf_:""; }
  size_t length() const { return len_; }
  bool overflowed() const { return overflow_; }
private:
  char* buf_;size_t cap_,len_;bool overflow_;
};

static void mc2Indent(Stream& out,size_t count){while(count--)out.print(' ');}

static bool mc2EqualI(const char* a,const char* b){
  if(!a||!b)return false;
  while(*a&&*b){char x=*a++,y=*b++;if(x>='a'&&x<='z')x-=32;if(y>='a'&&y<='z')y-=32;if(x!=y)return false;}
  return *a==0&&*b==0;
}

MiniCliSchema::MiniCliSchema(MiniCli& cli):cli_(cli){}

MiniCliSchema& MiniCliSchema::command(const char* name,MiniCli::GlobalFn fn){
  if(!name||!*name||!fn||globalCount_>=MAX_GLOBALS){fail();return *this;}
  MiniCli::GlobalCmd& c=globals_[globalCount_++];c.name=name;c.fn=fn;return *this;
}
MiniCliSchema& MiniCliSchema::commandArgs(const char* name,
                                          MiniCli::GlobalCmd::FnArgs fn,
                                          void* userData){
  if(!name||!*name||!fn||globalCount_>=MAX_GLOBALS){fail();return *this;}
  MiniCli::GlobalCmd& c=globals_[globalCount_++];
  c.name=name;c.fn=nullptr;c.fnArgs=fn;c.userData=userData;
  return *this;
}
MiniCliSchema& MiniCliSchema::helpCommand(const char* name){
  if(!name||!*name||globalCount_>=MAX_GLOBALS){fail();return *this;}
  MiniCli::GlobalCmd& c=globals_[globalCount_++];c.name=name;c.fn=nullptr;c.fnArgs=&printHelp;c.userData=this;return *this;
}
MiniCliSchema& MiniCliSchema::preDispatch(MiniCli::PreDispatchFn fn){preDispatch_=fn;return *this;}
MiniCliSchema& MiniCliSchema::onOk(MiniCli::OkHook fn){okHook_=fn;responseEnabled_=false;return *this;}
MiniCliSchema& MiniCliSchema::response(const char* text){
  if(!text||!*text){fail();return *this;}responseText_=text;responseEnabled_=true;okHook_=nullptr;return *this;
}
MiniCliSchema& MiniCliSchema::responseNone(){responseEnabled_=false;okHook_=nullptr;return *this;}

uint8_t MiniCliSchema::addObject(const char* name,bool indexed,uint8_t min1,uint8_t max1){
  if(!name||!*name||objectCount_>=MAX_OBJECTS||(indexed&&(min1==0||max1<min1))){fail();return 0xFF;}
  uint8_t i=objectCount_++;MiniCli::ObjectSpec& o=objects_[i];o.name=name;o.indexed=indexed;
  o.idxMin1=indexed?min1:1;o.idxMax1=indexed?max1:1;o.flags=0;o.onQuery=nullptr;o.postApply=nullptr;
  o.fields=&fields_[fieldCount_];o.fieldCount=0;o.subs=&subs_[subCount_];o.subCount=0;
  o.selectorParse=nullptr;o.selectorParseEx=nullptr;o.maxKvPerCmd=1;o.onQueryEx=nullptr;o.onQueryAllBeginEx=nullptr;o.queryAllCount=0;o.queryAllStart0=0;
  objectMeta_[i].owner=this;objectMeta_[i].objectIndex=i;o.userData=&objectMeta_[i];return i;
}
MiniCliSchema::ObjectBuilder MiniCliSchema::object(const char* name){return ObjectBuilder(*this,addObject(name,false,1,1));}
MiniCliSchema::ObjectBuilder MiniCliSchema::indexedObject(const char* name,uint8_t min1,uint8_t max1){return ObjectBuilder(*this,addObject(name,true,min1,max1));}

bool MiniCliSchema::addField(uint8_t oi,int8_t si,const MiniCli::Field& f){
  if(oi>=objectCount_||fieldCount_>=MAX_FIELDS||!f.key||!*f.key){fail();return false;}
  if(si>=0&&(uint8_t)si>=subCount_){fail();return false;}
  MiniCli::ObjectSpec& o=objects_[oi];FieldDoc& d=fieldDocs_[fieldCount_];d.objectIndex=oi;d.key=f.key;
  d.subName=si>=0?subs_[si].name:nullptr;
  if(si<0){if(o.subCount){fail();return false;}fields_[fieldCount_++]=f;++o.fieldCount;o.subs=&subs_[subCount_];return true;}
  fields_[fieldCount_++]=f;++subs_[si].fieldCount;return true;
}
int8_t MiniCliSchema::addSub(uint8_t oi,const char* name,const MiniCli::SelectorSpec* selector,uint8_t maxp){
  if(oi>=objectCount_||!name||!*name||subCount_>=MAX_SUBS){fail();return -1;}
  MiniCli::ObjectSpec& o=objects_[oi];uint8_t i=subCount_++;MiniCli::SubSpec& s=subs_[i];
  s.name=name;s.fields=&fields_[fieldCount_];s.fieldCount=0;s.maxKvPerCmd=maxp?maxp:1;s.selector=selector;
  ++o.subCount;o.flags|=MiniCli::OBJ_ALLOW_SUBS;if(maxp>1)o.flags|=MiniCli::OBJ_ALLOW_MULTI_KV;return (int8_t)i;
}
uint8_t MiniCliSchema::createBinding(uint8_t oi,int8_t si,const char* name,ValueKind kind){
  if(oi>=objectCount_||bindingCount_>=MAX_BINDINGS||!name||!*name||kind==VK_INVALID){fail();return 0xFF;}
  uint8_t bi=bindingCount_++;Binding& b=bindings_[bi];b.key=name;b.kind=kind;
  MiniCli::Field f{};f.key=name;f.kind=MiniCli::FK_KV;f.kv=&applyBinding;f.userData=&b;
  if(!addField(oi,si,f))return 0xFF;
  ObjectBuilder(*this,oi).autoQuery();return bi;
}

MiniCliSchema::SelectedCallback* MiniCliSchema::createSelectedCallback(MiniCliSchema::SelectedCallbackFn fn){
  if(!fn||selectedCallbackCount_>=MAX_SELECTED_CALLBACKS){fail();return nullptr;}
  SelectedCallback& cb=selectedCallbacks_[selectedCallbackCount_++];cb.fn=fn;return &cb;
}
MiniCliSchema::SelectedCallback* MiniCliSchema::createSelectedAction(MiniCliSchema::SelectedActionFn fn){
  if(!fn||selectedCallbackCount_>=MAX_SELECTED_CALLBACKS){fail();return nullptr;}
  SelectedCallback& cb=selectedCallbacks_[selectedCallbackCount_++];cb.actionFn=fn;return &cb;
}

bool MiniCliSchema::applySelectedParam(MiniCli::Ctx& ctx,MiniCli::StrView value,bool& changed){
  SelectedCallback* cb=static_cast<SelectedCallback*>(ctx.fieldUserData);
  return cb&&cb->fn?cb->fn(ctx,ctx.objIdx0,value,changed):false;
}

bool MiniCliSchema::applySelectedAction(MiniCli::Ctx& ctx,MiniCli::StrView args,bool& changed){
  SelectedCallback* cb=static_cast<SelectedCallback*>(ctx.fieldUserData);
  return cb&&cb->fn?cb->fn(ctx,ctx.objIdx0,args,changed):false;
}
bool MiniCliSchema::applySelectedActionNative(MiniCli::Ctx& ctx,MiniCli::StrView,bool& changed){
  SelectedCallback* cb=static_cast<SelectedCallback*>(ctx.fieldUserData);
  return cb&&cb->actionFn?cb->actionFn(ctx,ctx.objIdx0,changed):false;
}
bool MiniCliSchema::apply(){
  if(!valid_)return false;
  cli_.setPreDispatch(preDispatch_);cli_.setGlobals(globals_,globalCount_);
  cli_.setObjects(objects_,objectCount_);
  if(okHook_)cli_.setOkHook(okHook_);
  else if(responseEnabled_)cli_.setOkHookEx(&MiniCliSchema::printResponse,this);
  else cli_.setOkHook(nullptr);
  return true;
}

MiniCliSchema::ObjectBuilder::ObjectBuilder(MiniCliSchema& owner,uint8_t oi):owner_(&owner),objectIndex_(oi),activeSub_(-1){}
bool MiniCliSchema::ObjectBuilder::valid()const{return owner_&&owner_->valid()&&objectIndex_<owner_->objectCount_;}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::query(MiniCli::QueryFn fn){
  if(!valid()||!fn){if(owner_)owner_->fail();return *this;}MiniCli::ObjectSpec& o=owner_->objectAt(objectIndex_);
  o.onQuery=fn;o.onQueryEx=nullptr;o.flags|=MiniCli::OBJ_ALLOW_QUERY_INLINE;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::autoQuery(){
  if(!valid())return *this;
  MiniCli::ObjectSpec& o=owner_->objectAt(objectIndex_);
  if(!o.onQuery)o.onQueryEx=&MiniCliSchema::queryBindings;
  if(owner_->objectMeta_[objectIndex_].selectorCodec)o.onQueryAllBeginEx=&MiniCliSchema::queryAllPrelude;
  o.flags|=MiniCli::OBJ_ALLOW_QUERY_INLINE;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::queryAll(){
  if(!valid())return *this;
  MiniCli::ObjectSpec& o=owner_->objectAt(objectIndex_);
  if(!o.indexed){owner_->fail();return *this;}
  o.queryAllStart0=(uint8_t)(o.idxMin1-1);o.queryAllCount=(uint8_t)(o.idxMax1-o.idxMin1+1);
  o.flags|=MiniCli::OBJ_ALLOW_QUERY_INLINE;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::queryAll(uint8_t count){
  if(!valid()||!count){if(owner_)owner_->fail();return *this;}
  MiniCli::ObjectSpec& o=owner_->objectAt(objectIndex_);o.queryAllStart0=0;o.queryAllCount=count;
  if(owner_->objectMeta_[objectIndex_].selectorCodec && o.onQueryEx==&MiniCliSchema::queryBindings)o.onQueryAllBeginEx=&MiniCliSchema::queryAllPrelude;
  o.flags|=MiniCli::OBJ_ALLOW_QUERY_INLINE;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::postApply(MiniCli::PostApplyFn fn){if(valid())owner_->objectAt(objectIndex_).postApply=fn;return *this;}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::param(const char* name,MiniCli::ApplyKVFn fn){
  if(!valid()||!fn){if(owner_)owner_->fail();return *this;}MiniCli::Field f{};f.key=name;f.kind=MiniCli::FK_KV;f.kv=fn;owner_->addField(objectIndex_,activeSub_,f);return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::paramSelected(const char* name,MiniCliSchema::SelectedCallbackFn fn){
  if(!valid()||!fn){if(owner_)owner_->fail();return *this;}
  SelectedCallback* cb=owner_->createSelectedCallback(fn);if(!cb)return *this;
  MiniCli::Field f{};f.key=name;f.kind=MiniCli::FK_KV;f.kv=&MiniCliSchema::applySelectedParam;f.userData=cb;
  owner_->addField(objectIndex_,activeSub_,f);return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::indexedParam(const char* name,uint8_t min1,uint8_t max1,MiniCli::ApplyKVExFn fn){
  if(!valid()||!fn||!min1||max1<min1){if(owner_)owner_->fail();return *this;}MiniCli::Field f{};
  f.key=name;f.kind=MiniCli::FK_KVEX;f.kvEx=fn;f.keyMin1=min1;f.keyMax1=max1;owner_->addField(objectIndex_,activeSub_,f);return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::action(const char* name,MiniCli::ApplyVerbFn fn){
  if(!valid()||!fn){if(owner_)owner_->fail();return *this;}MiniCli::Field f{};f.key=name;f.kind=MiniCli::FK_VERB;f.verb=fn;
  owner_->addField(objectIndex_,activeSub_,f);owner_->objectAt(objectIndex_).flags|=MiniCli::OBJ_ALLOW_BARE_VERB;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::actionSelected(const char* name,MiniCliSchema::SelectedActionFn fn){
  if(!valid()||!fn){if(owner_)owner_->fail();return *this;}
  SelectedCallback* cb=owner_->createSelectedAction(fn);if(!cb)return *this;
  MiniCli::Field f{};f.key=name;f.kind=MiniCli::FK_VERB;f.verb=&MiniCliSchema::applySelectedActionNative;f.userData=cb;
  owner_->addField(objectIndex_,activeSub_,f);owner_->objectAt(objectIndex_).flags|=MiniCli::OBJ_ALLOW_BARE_VERB;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::actionSelected(const char* name,MiniCliSchema::SelectedCallbackFn fn){
  if(!valid()||!fn){if(owner_)owner_->fail();return *this;}
  SelectedCallback* cb=owner_->createSelectedCallback(fn);if(!cb)return *this;
  MiniCli::Field f{};f.key=name;f.kind=MiniCli::FK_VERB;f.verb=&MiniCliSchema::applySelectedAction;f.userData=cb;
  owner_->addField(objectIndex_,activeSub_,f);owner_->objectAt(objectIndex_).flags|=MiniCli::OBJ_ALLOW_BARE_VERB;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::selector(MiniCli::SelectorParseFn fn){
  if(!valid()||!fn){if(owner_)owner_->fail();return *this;}MiniCli::ObjectSpec& o=owner_->objectAt(objectIndex_);
  o.selectorParse=fn;o.flags|=MiniCli::OBJ_ALLOW_SELECTOR;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::selector(const MiniCliSelectorCodec& codec){
  if(!valid()){if(owner_)owner_->fail();return *this;}
  MiniCli::ObjectSpec& o=owner_->objectAt(objectIndex_);owner_->objectMeta_[objectIndex_].selectorCodec=&codec;
  o.selectorParse=nullptr;o.selectorParseEx=&MiniCliSchema::parseSelector;o.flags|=MiniCli::OBJ_ALLOW_SELECTOR;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::selectorSyntax(const char* syntax){
  if(valid())owner_->objectMeta_[objectIndex_].selectorSyntax=syntax;
  return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::topic(const char* summary){
  if(valid())owner_->objectMeta_[objectIndex_].summary=summary;
  return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::describe(const char* field,const char* description){
  if(!valid())return *this;
  FieldDoc* d=owner_->findDoc(objectIndex_,field);if(!d)owner_->fail();else d->description=description;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::usage(const char* field,const char* syntax){
  if(!valid())return *this;
  FieldDoc* d=owner_->findDoc(objectIndex_,field);if(!d)owner_->fail();else d->usage=syntax;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::example(const char* field,const char* command){
  if(!valid())return *this;
  FieldDoc* d=owner_->findDoc(objectIndex_,field);if(!d)owner_->fail();else d->example=command;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::multiple(uint8_t n){
  if(!valid()||n<2){if(owner_)owner_->fail();return *this;}MiniCli::ObjectSpec& o=owner_->objectAt(objectIndex_);
  o.flags|=MiniCli::OBJ_ALLOW_MULTI_KV;o.maxKvPerCmd=n;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::queryAfterExec(bool enabled){
  if(!valid())return *this;
  MiniCli::ObjectSpec& o=owner_->objectAt(objectIndex_);
  if(enabled)o.flags|=MiniCli::OBJ_QUERY_AFTER_EXEC;else o.flags&=(uint16_t)~MiniCli::OBJ_QUERY_AFTER_EXEC;return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::sub(const char* name,const MiniCli::SelectorSpec* selector,uint8_t maxp){
  if(!valid()||activeSub_>=0){if(owner_)owner_->fail();return *this;}activeSub_=owner_->addSub(objectIndex_,name,selector,maxp);return *this;
}
MiniCliSchema::ObjectBuilder& MiniCliSchema::ObjectBuilder::endSub(){activeSub_=-1;return *this;}

bool MiniCliSchema::BindingBuilder::valid()const{return owner_&&owner_->valid()&&index_<owner_->bindingCount_;}
MiniCliSchema::BindingBuilder& MiniCliSchema::BindingBuilder::range(double min,double max){
  if(!valid()||max<min){if(owner_)owner_->fail();return *this;}Binding& b=owner_->bindings_[index_];b.hasRange=true;b.minValue=min;b.maxValue=max;return *this;
}
MiniCliSchema::BindingBuilder& MiniCliSchema::BindingBuilder::decimals(uint8_t n){if(!valid()||n>6){if(owner_)owner_->fail();return *this;}owner_->bindings_[index_].decimals=n;return *this;}
MiniCliSchema::BindingBuilder& MiniCliSchema::BindingBuilder::help(const char* text){if(valid())owner_->bindings_[index_].description=text;return *this;}
MiniCliSchema::BindingBuilder& MiniCliSchema::BindingBuilder::unit(const char* text){if(valid())owner_->bindings_[index_].unit=text;return *this;}

MiniCliSchema::FieldDoc* MiniCliSchema::findDoc(uint8_t oi,const char* key){
  for(uint8_t i=0;i<fieldCount_;++i)if(fieldDocs_[i].objectIndex==oi&&mc2EqualI(fieldDocs_[i].key,key))return &fieldDocs_[i];
  return nullptr;
}
const MiniCliSchema::FieldDoc* MiniCliSchema::findDoc(uint8_t oi,const char* key)const{
  for(uint8_t i=0;i<fieldCount_;++i)if(fieldDocs_[i].objectIndex==oi&&mc2EqualI(fieldDocs_[i].key,key))return &fieldDocs_[i];
  return nullptr;
}

bool MiniCliSchema::parseNumber(MiniCli::StrView v,double& result,bool integerOnly){
  if(!v.p||!v.n||v.n>=48)return false;
  char text[48];memcpy(text,v.p,v.n);text[v.n]=0;errno=0;char* end=nullptr;
  result=strtod(text,&end);return !errno&&end!=text&&*end==0&&isfinite(result)&&(!integerOnly||floor(result)==result);
}
bool MiniCliSchema::assignBinding(Binding& b,void* address,double value,bool& changed){
  if(!address)return false;
#define MC2_ASSIGN(T) do{T next=(T)value;T& current=*static_cast<T*>(address);changed=current!=next;current=next;return true;}while(0)
  switch(b.kind){case VK_BOOL:{bool next=value!=0;bool& current=*static_cast<bool*>(address);changed=current!=next;current=next;return true;}
    case VK_U8:MC2_ASSIGN(uint8_t);case VK_U16:MC2_ASSIGN(uint16_t);case VK_U32:MC2_ASSIGN(uint32_t);
    case VK_I8:MC2_ASSIGN(int8_t);case VK_I16:MC2_ASSIGN(int16_t);case VK_I32:MC2_ASSIGN(int32_t);case VK_FLOAT:MC2_ASSIGN(float);default:return false;}
#undef MC2_ASSIGN
}

bool MiniCliSchema::applyBinding(MiniCli::Ctx& ctx,MiniCli::StrView value,bool& changed){
  Binding* b=static_cast<Binding*>(ctx.fieldUserData);if(!b||!b->address)return false;
  void* address=b->address(*b,ctx.objIdx0);if(!address)return false;
  if(b->kind==VK_CUSTOM){
    if(!b->codec)return false;
    return b->codec->apply(value,address,changed,ctx.out);
  }
  double parsed=0;bool choice=false;
  if(b->choices){for(uint8_t i=0;i<b->choiceCount;++i){const char* name=b->choices[i].name;if(!name||strlen(name)!=value.n)continue;
    bool same=true;for(uint16_t p=0;p<value.n;++p){char a=value.p[p],c=name[p];if(a>='a'&&a<='z')a-=32;if(c>='a'&&c<='z')c-=32;if(a!=c){same=false;break;}}
    if(same){parsed=b->choices[i].value;choice=true;break;}}}
  if(!choice&&!parseNumber(value,parsed,b->kind!=VK_FLOAT)){
    ctx.out.print("ERR ");ctx.out.print(ctx.objName);ctx.out.print(' ');ctx.out.print(b->key);ctx.out.println(" BAD_VALUE");return false;
  }
  if(b->kind==VK_BOOL&&parsed!=0&&parsed!=1){ctx.out.print("ERR ");ctx.out.print(b->key);ctx.out.println(" expected 0|1");return false;}
  if(b->hasRange&&(parsed<b->minValue||parsed>b->maxValue)){
    ctx.out.print("ERR ");ctx.out.print(b->key);ctx.out.print(" RANGE=");printCompact(b->minValue,ctx.out);ctx.out.print("..");printCompact(b->maxValue,ctx.out);ctx.out.println();return false;
  }
  if((b->kind==VK_U8&&(parsed<0||parsed>255))||(b->kind==VK_U16&&(parsed<0||parsed>65535))||
     (b->kind==VK_U32&&(parsed<0||parsed>4294967295.0))||(b->kind==VK_I8&&(parsed< -128||parsed>127))||
     (b->kind==VK_I16&&(parsed< -32768||parsed>32767))||(b->kind==VK_I32&&(parsed< -2147483648.0||parsed>2147483647.0))){
    ctx.out.print("ERR ");ctx.out.print(b->key);ctx.out.println(" TYPE_RANGE");return false;
  }
  return assignBinding(*b,address,parsed,changed);
}

void MiniCliSchema::printBindingValue(const Binding& b,const void* address,Stream& out){
  if(!address){out.print('?');return;}int32_t enumValue=0;
  switch(b.kind){case VK_BOOL:out.print(*static_cast<const bool*>(address)?1:0);return;
    case VK_U8:enumValue=*static_cast<const uint8_t*>(address);break;
    case VK_U16:enumValue=*static_cast<const uint16_t*>(address);break;
    case VK_U32:out.print(*static_cast<const uint32_t*>(address));return;
    case VK_I8:enumValue=*static_cast<const int8_t*>(address);break;
    case VK_I16:enumValue=*static_cast<const int16_t*>(address);break;
    case VK_I32:enumValue=*static_cast<const int32_t*>(address);break;
    case VK_FLOAT:{char format[8],text[48];snprintf(format,sizeof(format),"%%.%uf",b.decimals);
      snprintf(text,sizeof(text),format,(double)*static_cast<const float*>(address));out.print(text);return;}
    case VK_CUSTOM:if(b.codec)b.codec->print(address,out);else out.print('?');return;
    default:out.print('?');return;}
  if(b.choices){for(uint8_t i=0;i<b.choiceCount;++i)if(b.choices[i].value==enumValue){out.print(b.choices[i].name);return;}}
  out.print(enumValue);
}
void MiniCliSchema::printCompact(double value,Stream& out){char text[32];snprintf(text,sizeof(text),"%g",value);out.print(text);}

void MiniCliSchema::queryBindings(void* userData,uint8_t objIdx0,Stream& out){
  ObjectMeta* meta=static_cast<ObjectMeta*>(userData);if(meta&&meta->owner)meta->owner->printObjectQuery(meta->objectIndex,objIdx0,out);
}
void MiniCliSchema::queryAllPrelude(void* userData,uint8_t,Stream& out){
  ObjectMeta* meta=static_cast<ObjectMeta*>(userData);if(meta&&meta->owner)meta->owner->printObjectGlobals(meta->objectIndex,out);
}
bool MiniCliSchema::parseSelector(void* userData,MiniCli::StrView text,uint8_t& index0){
  ObjectMeta* meta=static_cast<ObjectMeta*>(userData);return meta&&meta->selectorCodec&&meta->selectorCodec->parse(text,index0);
}
void MiniCliSchema::printObjectQuery(uint8_t oi,uint8_t objIdx0,Stream& out)const{
  if(oi>=objectCount_)return;
  const MiniCli::ObjectSpec& o=objects_[oi];

  // Build the object/selector prefix once (e.g. "SERVO1", "SX P3", "TRIG S2:T3").
  char prefixBuf[64];MiniCliCaptureStream prefix(prefixBuf,sizeof(prefixBuf));
  prefix.print(o.name);
  if(o.indexed&&!objectMeta_[oi].selectorCodec)prefix.print((unsigned int)(objIdx0+1));
  if(objectMeta_[oi].selectorCodec){prefix.print(' ');objectMeta_[oi].selectorCodec->print(objIdx0,prefix);}
  if(prefix.overflowed()){out.println("ERR QUERY PREFIX_TOO_LONG");return;}

  // Automatic QUERY layout: fields are packed on lines up to this width.
  // Continuation lines align below the first parameter. Units stay attached
  // to their value (1500us, 180deg/s) to keep the output compact.
  static constexpr size_t QUERY_WIDTH=92;
  out.print(prefix.c_str());size_t column=prefix.length();bool any=false;

  for(uint8_t i=0;i<o.fieldCount;++i){
    const MiniCli::Field& f=o.fields[i];if(f.kv!=&applyBinding||!f.userData)continue;
    Binding& b=*static_cast<Binding*>(f.userData);
    // On selector queries (SX P3?), direct/global bindings belong to the object, not the selected item.
    if(objectMeta_[oi].selectorCodec && b.count==1)continue;

    char tokenBuf[128];MiniCliCaptureStream token(tokenBuf,sizeof(tokenBuf));
    token.print(b.key);token.print('=');printBindingValue(b,b.address(b,objIdx0),token);
    if(b.unit&&*b.unit)token.print(b.unit);

    if(token.overflowed()){
      // Extremely long custom values are rare. Keep the query correct rather
      // than silently truncating: start a fresh line and render directly.
      if(any)out.println();else out.print(' ');
      mc2Indent(out,prefix.length()+1);out.print(b.key);out.print('=');
      printBindingValue(b,b.address(b,objIdx0),out);if(b.unit&&*b.unit)out.print(b.unit);
      column=prefix.length()+1+strlen(b.key)+1;any=true;continue;
    }

    const size_t needed=1+token.length();
    if(any && column+needed>QUERY_WIDTH){
      out.println();mc2Indent(out,prefix.length()+1);out.print(token.c_str());
      column=prefix.length()+1+token.length();
    }else{
      out.print(' ');out.print(token.c_str());column+=needed;
    }
    any=true;
  }
  out.println();
}
void MiniCliSchema::printObjectGlobals(uint8_t oi,Stream& out)const{
  if(oi>=objectCount_ || !objectMeta_[oi].selectorCodec)return;
  const MiniCli::ObjectSpec& o=objects_[oi];
  bool any=false;size_t column=strlen(o.name);
  static constexpr size_t QUERY_WIDTH=92;
  for(uint8_t i=0;i<o.fieldCount;++i){
    const MiniCli::Field& f=o.fields[i];if(f.kv!=&applyBinding||!f.userData)continue;
    Binding& b=*static_cast<Binding*>(f.userData);if(b.count!=1)continue;
    char tokenBuf[128];MiniCliCaptureStream token(tokenBuf,sizeof(tokenBuf));
    token.print(b.key);token.print('=');printBindingValue(b,b.address(b,0),token);if(b.unit&&*b.unit)token.print(b.unit);
    if(token.overflowed())continue;
    const size_t needed=1+token.length();
    if(!any){out.print(o.name);out.print(' ');out.print(token.c_str());column=strlen(o.name)+needed;any=true;continue;}
    if(column+needed>QUERY_WIDTH){out.println();mc2Indent(out,strlen(o.name)+1);out.print(token.c_str());column=strlen(o.name)+1+token.length();}
    else{out.print(' ');out.print(token.c_str());column+=needed;}
  }
  if(any)out.println();
}
bool MiniCliSchema::printHelp(void* userData,const char* args,Stream& out){
  MiniCliSchema* s=static_cast<MiniCliSchema*>(userData);if(!s)return false;s->printSchemaHelp(args,out);return true;
}
void MiniCliSchema::printResponse(void* userData,uint8_t,Stream& out){
  MiniCliSchema* schema=static_cast<MiniCliSchema*>(userData);
  if(schema&&schema->responseEnabled_&&schema->responseText_)out.println(schema->responseText_);
}

void MiniCliSchema::printSchemaHelp(const char* args,Stream& out)const{
  while(args&&(*args==' '||*args=='\t'))++args;
  char topic[32]={0},field[32]={0};
  if(args&&*args){size_t n=0;while(*args&&*args!=' '&&*args!='\t'&&n+1<sizeof(topic))topic[n++]=*args++;
    while(*args==' '||*args=='\t')++args;
    n=0;while(*args&&*args!=' '&&*args!='\t'&&n+1<sizeof(field))field[n++]=*args++;}

  if(!topic[0]){
    out.println("HELP TOPICS:");
    for(uint8_t oi=0;oi<objectCount_;++oi){out.print("  ");out.print(objects_[oi].name);
      if(objectMeta_[oi].summary){out.print(" - ");out.print(objectMeta_[oi].summary);}out.println();}
    out.println("Use: HELP <TOPIC> or HELP <TOPIC> <FIELD>");return;
  }

  uint8_t oi=0xFF;for(uint8_t i=0;i<objectCount_;++i)if(mc2EqualI(objects_[i].name,topic)){oi=i;break;}
  if(oi==0xFF){out.print("ERR HELP UNKNOWN_TOPIC: ");out.println(topic);return;}
  const MiniCli::ObjectSpec& o=objects_[oi];

  if(!field[0]){
    out.print("HELP ");out.print(o.name);if(objectMeta_[oi].summary){out.print(" - ");out.print(objectMeta_[oi].summary);}out.println();
    if(o.flags&MiniCli::OBJ_ALLOW_QUERY_INLINE){out.print("  ");out.print(o.name);if(o.indexed&&!objectMeta_[oi].selectorCodec)out.print("<n>");
      if(objectMeta_[oi].selectorCodec){out.print(' ');objectMeta_[oi].selectorCodec->printHelp(out);}
      else if(objectMeta_[oi].selectorSyntax){out.print(' ');out.print(objectMeta_[oi].selectorSyntax);}
      out.println("?");}
    for(uint8_t i=0;i<fieldCount_;++i){const FieldDoc& d=fieldDocs_[i];if(d.objectIndex!=oi)continue;
      const MiniCli::Field& f=fields_[i];Binding* b=static_cast<Binding*>(f.userData);
      out.print("  ");out.print(o.name);if(o.indexed&&!objectMeta_[oi].selectorCodec)out.print("<n>");
      const bool fieldNeedsSelector=!(b&&b->count==1);
      if(objectMeta_[oi].selectorCodec&&fieldNeedsSelector){out.print(' ');objectMeta_[oi].selectorCodec->printHelp(out);}else if(objectMeta_[oi].selectorSyntax&&fieldNeedsSelector){out.print(' ');out.print(objectMeta_[oi].selectorSyntax);}
      if(d.subName){out.print(' ');out.print(d.subName);}out.print(' ');
      if(d.usage)out.print(d.usage);else{out.print(f.key);if(f.kind!=MiniCli::FK_VERB)out.print("=<value>");}
      if(b&&b->hasRange){out.print(" [");printCompact(b->minValue,out);out.print("..");printCompact(b->maxValue,out);out.print(']');}
      if(b&&b->choices){out.print(" {");for(uint8_t c=0;c<b->choiceCount;++c){if(c)out.print('|');out.print(b->choices[c].name);}out.print('}');}
      if(b&&b->codec){out.print(" {");b->codec->printHelp(out);out.print('}');}
      const char* desc=b&&b->description?b->description:d.description;if(desc){out.print(" - ");out.print(desc);}out.println();}
    return;
  }

  const FieldDoc* d=findDoc(oi,field);if(!d){out.print("ERR HELP UNKNOWN_FIELD: ");out.println(field);return;}
  const MiniCli::Field* f=nullptr;for(uint8_t i=0;i<fieldCount_;++i)if(&fieldDocs_[i]==d){f=&fields_[i];break;}
  if(!f)return;
  Binding* b=static_cast<Binding*>(f->userData);
  out.print("HELP ");out.print(o.name);out.print(' ');out.println(f->key);
  out.print("  Syntax: ");out.print(o.name);if(o.indexed&&!objectMeta_[oi].selectorCodec)out.print("<n>");
  const bool fieldNeedsSelector=!(b&&b->count==1);
  if(objectMeta_[oi].selectorCodec&&fieldNeedsSelector){out.print(' ');objectMeta_[oi].selectorCodec->printHelp(out);}else if(objectMeta_[oi].selectorSyntax&&fieldNeedsSelector){out.print(' ');out.print(objectMeta_[oi].selectorSyntax);}
  out.print(' ');if(d->usage)out.print(d->usage);else{out.print(f->key);if(f->kind!=MiniCli::FK_VERB)out.print("=<value>");}out.println();
  const char* desc=b&&b->description?b->description:d->description;if(desc){out.print("  ");out.println(desc);}
  if(b&&b->hasRange){out.print("  Range: ");printCompact(b->minValue,out);out.print("..");printCompact(b->maxValue,out);out.println();}
  if(b&&b->choices){out.print("  Values: ");for(uint8_t c=0;c<b->choiceCount;++c){if(c)out.print(" | ");out.print(b->choices[c].name);}out.println();}
  if(b&&b->codec){out.print("  Values: ");b->codec->printHelp(out);out.println();}
  if(d->example){out.print("  Example: ");out.println(d->example);}
}
