#pragma once
#include "MiniCli.h"
#include "MiniCliCodecs.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <type_traits>

class MiniCliSchema {
public:
  static constexpr uint8_t MAX_GLOBALS=24, MAX_OBJECTS=24, MAX_FIELDS=160,
                           MAX_SUBS=24, MAX_BINDINGS=128, MAX_SELECTED_CALLBACKS=32;
  struct Choice { const char* name; int32_t value; };
  // Callback receiving the object selector/index directly.
  // Example: SX P3 FX=NEON -> selectedIndex0 == 2.
  using SelectedCallbackFn = bool (*)(MiniCli::Ctx& ctx,uint8_t selectedIndex0,MiniCli::StrView value,bool& changed);
  // Native selected action: an action has no artificial value argument.
  using SelectedActionFn = bool (*)(MiniCli::Ctx& ctx,uint8_t selectedIndex0,bool& changed);

private:
  enum ValueKind : uint8_t { VK_BOOL,VK_U8,VK_U16,VK_U32,VK_I8,VK_I16,VK_I32,VK_FLOAT,VK_CUSTOM,VK_INVALID };
  struct Binding {
    const char* key=nullptr; void* base=nullptr; uint16_t count=1;
    ValueKind kind=VK_INVALID; void* (*address)(Binding&,uint8_t)=nullptr;
    uint8_t memberData[16]{}; bool hasRange=false; double minValue=0,maxValue=0;
    uint8_t decimals=2; const Choice* choices=nullptr; uint8_t choiceCount=0;
    const char* description=nullptr; const char* unit=nullptr;
    const MiniCliValueCodec* codec=nullptr;
  };
  struct SelectedCallback {
    SelectedCallbackFn fn=nullptr;
    SelectedActionFn actionFn=nullptr;
  };
  struct ObjectMeta {
    MiniCliSchema* owner=nullptr; uint8_t objectIndex=0;
    const char* summary=nullptr; const char* selectorSyntax=nullptr;
    const MiniCliSelectorCodec* selectorCodec=nullptr;
  };
  struct FieldDoc {
    uint8_t objectIndex=0; const char* key=nullptr; const char* subName=nullptr;
    const char* description=nullptr; const char* usage=nullptr; const char* example=nullptr;
  };

public:
  class BindingBuilder {
  public:
    BindingBuilder():owner_(nullptr),index_(0xFF){}
    BindingBuilder& range(double minimum,double maximum);
    BindingBuilder& decimals(uint8_t count);
    BindingBuilder& help(const char* text);
    BindingBuilder& unit(const char* text);
    bool valid() const;
  private:
    friend class MiniCliSchema; friend class ObjectBuilder;
    BindingBuilder(MiniCliSchema& owner,uint8_t index):owner_(&owner),index_(index){}
    MiniCliSchema* owner_; uint8_t index_;
  };

  class ObjectBuilder {
  public:
    ObjectBuilder(MiniCliSchema& owner,uint8_t objectIndex);
    ObjectBuilder& query(MiniCli::QueryFn fn);
    ObjectBuilder& autoQuery();
    // Enable OBJ? aggregate query. Indexed objects infer their full range.
    // Selector objects provide the number of selectable items, e.g. queryAll(16).
    ObjectBuilder& queryAll();
    ObjectBuilder& queryAll(uint8_t count);
    ObjectBuilder& postApply(MiniCli::PostApplyFn fn);
    ObjectBuilder& param(const char* name,MiniCli::ApplyKVFn fn);
    // Variant for selector/index aware callbacks. Avoids one wrapper per field.
    ObjectBuilder& paramSelected(const char* name,SelectedCallbackFn fn);
    ObjectBuilder& indexedParam(const char* name,uint8_t min1,uint8_t max1,MiniCli::ApplyKVExFn fn);
    ObjectBuilder& action(const char* name,MiniCli::ApplyVerbFn fn);
    // Same idea for bare actions: selected index is passed explicitly.
    ObjectBuilder& actionSelected(const char* name,SelectedActionFn fn);
    // Compatibility overload for v0.5.2 callbacks that still accept StrView args.
    ObjectBuilder& actionSelected(const char* name,SelectedCallbackFn fn);
    ObjectBuilder& rawAction(const char* name,MiniCli::ApplyVerbFn fn){return action(name,fn);}
    ObjectBuilder& selector(MiniCli::SelectorParseFn fn);
    ObjectBuilder& selector(const MiniCliSelectorCodec& codec);
    ObjectBuilder& selectorSyntax(const char* syntax);
    ObjectBuilder& topic(const char* summary);
    ObjectBuilder& describe(const char* field,const char* description);
    ObjectBuilder& usage(const char* field,const char* syntax);
    ObjectBuilder& example(const char* field,const char* command);
    ObjectBuilder& multiple(uint8_t maxParameters);
    ObjectBuilder& queryAfterExec(bool enabled=true);
    ObjectBuilder& sub(const char* name,const MiniCli::SelectorSpec* selector=nullptr,uint8_t maxParameters=1);
    ObjectBuilder& endSub();

    template<typename V> BindingBuilder bind(const char* name,V* variable){
      return owner_->addDirectBinding(objectIndex_,activeSub_,name,variable,valueKind<V>());
    }
    template<typename V> BindingBuilder bindCustom(const char* name,V* variable,const MiniCliValueCodec& codec){
      return owner_->addDirectCustomBinding(objectIndex_,activeSub_,name,variable,codec);
    }
    template<size_t N> BindingBuilder bindText(const char* name,MiniCliText<N>* variable){
      return owner_->addDirectCustomBinding(objectIndex_,activeSub_,name,variable,miniCliTextCodec<N>());
    }
    template<typename T,typename V,size_t N>
    BindingBuilder bindCustom(const char* name,T (&items)[N],V T::* member,const MiniCliValueCodec& codec){
      return owner_->addMemberCustomBinding(objectIndex_,activeSub_,name,items,(uint16_t)N,member,codec);
    }
    template<typename V,size_t N> BindingBuilder bindSelected(const char* name,V (&values)[N]){
      return owner_->addArrayBinding(objectIndex_,activeSub_,name,values,(uint16_t)N,valueKind<V>(),nullptr,0);
    }
    template<typename V,size_t N>
    BindingBuilder bindSelectedEnum(const char* name,V (&values)[N],const Choice* choices,uint8_t count){
      return owner_->addArrayBinding(objectIndex_,activeSub_,name,values,(uint16_t)N,valueKind<V>(),choices,count);
    }
    // Selector-oriented aliases for arrays of structures. The active selector
    // index is already carried by ctx.objIdx0, so these reuse the normal
    // member-binding engine while making selector schemas fully declarative.
    template<typename T,typename V,size_t N>
    BindingBuilder bindSelected(const char* name,T (&items)[N],V T::* member){
      return owner_->addMemberBinding(objectIndex_,activeSub_,name,items,(uint16_t)N,member,valueKind<V>(),nullptr,0);
    }
    template<typename T,typename V,size_t N>
    BindingBuilder bindSelectedEnum(const char* name,T (&items)[N],V T::* member,const Choice* choices,uint8_t count){
      return owner_->addMemberBinding(objectIndex_,activeSub_,name,items,(uint16_t)N,member,valueKind<V>(),choices,count);
    }
    template<typename T,typename V,size_t N>
    BindingBuilder bindSelectedCustom(const char* name,T (&items)[N],V T::* member,const MiniCliValueCodec& codec){
      return owner_->addMemberCustomBinding(objectIndex_,activeSub_,name,items,(uint16_t)N,member,codec);
    }
    template<typename T,size_t TextN,size_t N>
    BindingBuilder bindSelectedText(const char* name,T (&items)[N],MiniCliText<TextN> T::* member){
      return owner_->addMemberCustomBinding(objectIndex_,activeSub_,name,items,(uint16_t)N,member,miniCliTextCodec<TextN>());
    }
    template<typename T,size_t TextN,size_t N>
    BindingBuilder bindText(const char* name,T (&items)[N],MiniCliText<TextN> T::* member){
      return owner_->addMemberCustomBinding(objectIndex_,activeSub_,name,items,(uint16_t)N,member,miniCliTextCodec<TextN>());
    }
    template<typename T,typename V,size_t N>
    BindingBuilder bind(const char* name,T (&items)[N],V T::* member){
      return owner_->addMemberBinding(objectIndex_,activeSub_,name,items,(uint16_t)N,member,valueKind<V>(),nullptr,0);
    }
    template<typename T,typename V,size_t N>
    BindingBuilder bindEnum(const char* name,T (&items)[N],V T::* member,const Choice* choices,uint8_t count){
      return owner_->addMemberBinding(objectIndex_,activeSub_,name,items,(uint16_t)N,member,valueKind<V>(),choices,count);
    }
    template<typename V>
    BindingBuilder bindEnum(const char* name,V* variable,const Choice* choices,uint8_t count){
      BindingBuilder result=owner_->addDirectBinding(objectIndex_,activeSub_,name,variable,valueKind<V>());
      if(result.valid()){ Binding& b=owner_->bindings_[result.index_]; b.choices=choices; b.choiceCount=count; }
      return result;
    }
    bool valid() const;
  private:
    MiniCliSchema* owner_; uint8_t objectIndex_; int8_t activeSub_;
  };

  explicit MiniCliSchema(MiniCli& cli);
  MiniCliSchema& command(const char* name,MiniCli::GlobalFn fn);
  MiniCliSchema& commandArgs(const char* name,MiniCli::GlobalCmd::FnArgs fn,
                             void* userData=nullptr);
  MiniCliSchema& helpCommand(const char* name="HELP");
  MiniCliSchema& preDispatch(MiniCli::PreDispatchFn fn);
  MiniCliSchema& onOk(MiniCli::OkHook fn);
  MiniCliSchema& response(const char* text);
  MiniCliSchema& responseNone();
  ObjectBuilder object(const char* name);
  ObjectBuilder indexedObject(const char* name,uint8_t min1,uint8_t max1);
  bool apply(); bool valid()const{return valid_;}

private:
  friend class ObjectBuilder; friend class BindingBuilder;
  template<typename V> static ValueKind valueKind(){
    return std::is_same<V,bool>::value?VK_BOOL:std::is_same<V,uint8_t>::value?VK_U8:
      std::is_same<V,uint16_t>::value?VK_U16:std::is_same<V,uint32_t>::value?VK_U32:
      std::is_same<V,int8_t>::value?VK_I8:std::is_same<V,int16_t>::value?VK_I16:
      std::is_same<V,int32_t>::value?VK_I32:std::is_same<V,float>::value?VK_FLOAT:VK_INVALID;
  }
  template<typename V> static void* directAddress(Binding& b,uint8_t i){return i==0?static_cast<V*>(b.base):nullptr;}
  template<typename V> static void* arrayAddress(Binding& b,uint8_t i){
    return i<b.count?&static_cast<V*>(b.base)[i]:nullptr;
  }
  template<typename T,typename V> static void* memberAddress(Binding& b,uint8_t i){
    if(i>=b.count)return nullptr;
    V T::* member; memcpy(&member,b.memberData,sizeof(member));
    return &(static_cast<T*>(b.base)[i].*member);
  }
  template<typename V> BindingBuilder addDirectBinding(uint8_t oi,int8_t si,const char* name,V* variable,ValueKind kind){
    if(!variable||kind==VK_INVALID){fail();return BindingBuilder();}
    uint8_t i=createBinding(oi,si,name,kind); if(i==0xFF)return BindingBuilder();
    bindings_[i].base=variable; bindings_[i].count=1; bindings_[i].address=&directAddress<V>;
    return BindingBuilder(*this,i);
  }
  template<typename T,typename V> BindingBuilder addMemberBinding(uint8_t oi,int8_t si,const char* name,T* items,uint16_t count,V T::* member,ValueKind kind,const Choice* choices,uint8_t choiceCount){
    static_assert(sizeof(member)<=sizeof(Binding::memberData),"member pointer too large");
    if(!items||!count||kind==VK_INVALID){fail();return BindingBuilder();}
    uint8_t i=createBinding(oi,si,name,kind); if(i==0xFF)return BindingBuilder(); Binding& b=bindings_[i];
    b.base=items;b.count=count;b.address=&memberAddress<T,V>;memcpy(b.memberData,&member,sizeof(member));
    b.choices=choices;b.choiceCount=choiceCount;return BindingBuilder(*this,i);
  }
  template<typename V> BindingBuilder addArrayBinding(uint8_t oi,int8_t si,const char* name,V* values,uint16_t count,ValueKind kind,const Choice* choices,uint8_t choiceCount){
    if(!values||!count||kind==VK_INVALID){fail();return BindingBuilder();}
    uint8_t i=createBinding(oi,si,name,kind);if(i==0xFF)return BindingBuilder();Binding& b=bindings_[i];
    b.base=values;b.count=count;b.address=&arrayAddress<V>;b.choices=choices;b.choiceCount=choiceCount;
    return BindingBuilder(*this,i);
  }
  template<typename V> BindingBuilder addDirectCustomBinding(uint8_t oi,int8_t si,const char* name,V* value,const MiniCliValueCodec& codec){
    if(!value||codec.valueSize()!=sizeof(V)||sizeof(V)>64){fail();return BindingBuilder();}
    uint8_t i=createBinding(oi,si,name,VK_CUSTOM);if(i==0xFF)return BindingBuilder();Binding& b=bindings_[i];
    b.base=value;b.count=1;b.address=&directAddress<V>;b.codec=&codec;return BindingBuilder(*this,i);
  }
  template<typename T,typename V> BindingBuilder addMemberCustomBinding(uint8_t oi,int8_t si,const char* name,T* items,uint16_t count,V T::* member,const MiniCliValueCodec& codec){
    static_assert(sizeof(member)<=sizeof(Binding::memberData),"member pointer too large");
    if(!items||!count||codec.valueSize()!=sizeof(V)||sizeof(V)>64){fail();return BindingBuilder();}
    uint8_t i=createBinding(oi,si,name,VK_CUSTOM);if(i==0xFF)return BindingBuilder();Binding& b=bindings_[i];
    b.base=items;b.count=count;b.address=&memberAddress<T,V>;memcpy(b.memberData,&member,sizeof(member));b.codec=&codec;return BindingBuilder(*this,i);
  }
  uint8_t addObject(const char*,bool,uint8_t,uint8_t);
  bool addField(uint8_t,int8_t,const MiniCli::Field&);
  int8_t addSub(uint8_t,const char*,const MiniCli::SelectorSpec*,uint8_t);
  uint8_t createBinding(uint8_t,int8_t,const char*,ValueKind);
  MiniCli::ObjectSpec& objectAt(uint8_t i){return objects_[i];}
  void fail(){valid_=false;}
  static bool applyBinding(MiniCli::Ctx&,MiniCli::StrView,bool&);
  static bool applySelectedParam(MiniCli::Ctx&,MiniCli::StrView,bool&);
  static bool applySelectedAction(MiniCli::Ctx&,MiniCli::StrView,bool&);
  static bool applySelectedActionNative(MiniCli::Ctx&,MiniCli::StrView,bool&);
  SelectedCallback* createSelectedCallback(SelectedCallbackFn fn);
  SelectedCallback* createSelectedAction(SelectedActionFn fn);
  static bool parseSelector(void*,MiniCli::StrView,uint8_t&);
  static void queryBindings(void*,uint8_t,Stream&);
  static void queryAllPrelude(void*,uint8_t,Stream&);
  static bool printHelp(void*,const char*,Stream&);
  static void printResponse(void*,uint8_t,Stream&);
  static bool parseNumber(MiniCli::StrView,double&,bool);
  static bool assignBinding(Binding&,void*,double,bool&);
  static void printBindingValue(const Binding&,const void*,Stream&);
  static void printCompact(double,Stream&);
  void printObjectQuery(uint8_t,uint8_t,Stream&)const;
  void printObjectGlobals(uint8_t,Stream&)const;
  void printSchemaHelp(const char*,Stream&)const;
  FieldDoc* findDoc(uint8_t,const char*);
  const FieldDoc* findDoc(uint8_t,const char*)const;

  MiniCli& cli_; MiniCli::PreDispatchFn preDispatch_=nullptr; MiniCli::OkHook okHook_=nullptr;
  const char* responseText_="OK"; bool responseEnabled_=true;
  MiniCli::GlobalCmd globals_[MAX_GLOBALS]{}; MiniCli::ObjectSpec objects_[MAX_OBJECTS]{};
  MiniCli::Field fields_[MAX_FIELDS]{}; MiniCli::SubSpec subs_[MAX_SUBS]{};
  Binding bindings_[MAX_BINDINGS]{};
  SelectedCallback selectedCallbacks_[MAX_SELECTED_CALLBACKS]{}; ObjectMeta objectMeta_[MAX_OBJECTS]{};
  FieldDoc fieldDocs_[MAX_FIELDS]{};
  uint8_t globalCount_=0,objectCount_=0,fieldCount_=0,subCount_=0,bindingCount_=0,selectedCallbackCount_=0; bool valid_=true;
};
