#include "ConfigStore.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

ConfigStore::ConfigStore(const char* nameSpace,const char* partitionLabel){
  strncpy(_ns,nameSpace?nameSpace:"cfg",sizeof(_ns)-1); _ns[sizeof(_ns)-1]=0;
  strncpy(_partition,partitionLabel?partitionLabel:"nvs",sizeof(_partition)-1); _partition[sizeof(_partition)-1]=0;
}

bool ConfigStore::add(const char* name,uint16_t version,void* data,size_t size){
  if(_begun||!name||!*name||!data||!size||_blockCount>=MAX_BLOCKS||strlen(name)>=sizeof(_blocks[0].name)) return false;
  for(uint8_t i=0;i<_blockCount;i++) if(!strcmp(_blocks[i].name,name)) return false;
  Block& b=_blocks[_blockCount++]; memset(&b,0,sizeof(b)); strncpy(b.name,name,sizeof(b.name)-1); b.version=version; b.data=data; b.size=(uint32_t)size; return true;
}

bool ConfigStore::begin(){ _begun=true; _a=inspectBank('A',false); _b=inspectBank('B',false); return true; }
void ConfigStore::end(){ _begun=false; }

uint32_t ConfigStore::crc32(const uint8_t* data,size_t len){
  uint32_t c=0xFFFFFFFFUL;
  for(size_t i=0;i<len;i++){ c^=data[i]; for(uint8_t k=0;k<8;k++) c=(c>>1)^(0xEDB88320UL & (uint32_t)-(int32_t)(c&1)); }
  return ~c;
}

void ConfigStore::blockKey(char bank,uint8_t index,char out[8]){ snprintf(out,8,"%c%02u",bank,(unsigned)index); }
const char* ConfigStore::manifestKey(char bank){ return bank=='A'?"metaA":"metaB"; }

bool ConfigStore::readKey(const char* key,uint8_t*& data,size_t& len) const{
  Preferences p; if(!p.begin(_ns,true,_partition))return false; len=p.getBytesLength(key); if(!len){p.end();return false;}
  data=(uint8_t*)malloc(len); if(!data){p.end();return false;} size_t n=p.getBytes(key,data,len); p.end();
  if(n!=len){free(data);data=nullptr;len=0;return false;} return true;
}

bool ConfigStore::writeKey(const char* key,const uint8_t* data,size_t len) const{
  Preferences p; if(!p.begin(_ns,false,_partition))return false; size_t n=p.putBytes(key,data,len); p.end(); return n==len;
}

bool ConfigStore::removeKey(const char* key) const{
  Preferences p; if(!p.begin(_ns,false,_partition))return false; bool ok=p.remove(key); p.end(); return ok;
}

bool ConfigStore::writeBlock(char bank,uint8_t index,uint32_t generation,ManifestEntry& e) const{
  const Block& b=_blocks[index];
  const size_t len=sizeof(BlockHeader)+b.size;
  uint8_t* blob=(uint8_t*)malloc(len); if(!blob)return false;
  BlockHeader h{BLOCK_MAGIC,FORMAT_VERSION,b.version,generation,b.size,crc32((const uint8_t*)b.data,b.size)};
  memcpy(blob,&h,sizeof(h)); memcpy(blob+sizeof(h),b.data,b.size);
  char key[8]; blockKey(bank,index,key);
  bool ok=writeKey(key,blob,len); free(blob); if(!ok)return false;

  uint8_t* verify=nullptr; size_t n=0; if(!readKey(key,verify,n))return false;
  bool valid=false;
  if(n==len){ BlockHeader vh; memcpy(&vh,verify,sizeof(vh)); valid=vh.magic==BLOCK_MAGIC&&vh.formatVersion==FORMAT_VERSION&&vh.version==b.version&&vh.generation==generation&&vh.size==b.size&&vh.dataCrc==h.dataCrc&&crc32(verify+sizeof(vh),vh.size)==vh.dataCrc; }
  free(verify); if(!valid)return false;

  memset(&e,0,sizeof(e)); strncpy(e.name,b.name,sizeof(e.name)-1); e.version=b.version; e.index=index; e.size=b.size; e.dataCrc=h.dataCrc; return true;
}

bool ConfigStore::readBlock(char bank,const ManifestEntry& e,void* dst,bool apply,Result& r) const{
  char key[8]; blockKey(bank,(uint8_t)e.index,key); uint8_t* d=nullptr; size_t n=0;
  if(!readKey(key,d,n)){r=Result::CORRUPT;return false;}
  if(n<sizeof(BlockHeader)){free(d);r=Result::CORRUPT;return false;}
  BlockHeader h; memcpy(&h,d,sizeof(h));
  bool ok=h.magic==BLOCK_MAGIC&&h.formatVersion==FORMAT_VERSION&&h.version==e.version&&h.size==e.size&&n==sizeof(BlockHeader)+h.size&&h.dataCrc==e.dataCrc&&crc32(d+sizeof(BlockHeader),h.size)==h.dataCrc;
  if(ok&&apply&&dst) memcpy(dst,d+sizeof(BlockHeader),h.size);
  free(d); r=ok?Result::OK:Result::CORRUPT; return ok;
}

bool ConfigStore::writeManifest(char bank,uint32_t generation,const ManifestEntry* entries,uint8_t count) const{
  size_t entriesLen=(size_t)count*sizeof(ManifestEntry), len=sizeof(ManifestHeader)+entriesLen;
  uint8_t* blob=(uint8_t*)malloc(len); if(!blob)return false;
  ManifestHeader h{MANIFEST_MAGIC,FORMAT_VERSION,count,generation,crc32((const uint8_t*)entries,entriesLen)};
  memcpy(blob,&h,sizeof(h)); if(entriesLen)memcpy(blob+sizeof(h),entries,entriesLen);
  bool ok=writeKey(manifestKey(bank),blob,len); free(blob); if(!ok)return false;
  uint8_t* v=nullptr; size_t n=0; if(!readKey(manifestKey(bank),v,n))return false;
  bool valid=false; if(n==len){ManifestHeader vh;memcpy(&vh,v,sizeof(vh));valid=vh.magic==MANIFEST_MAGIC&&vh.formatVersion==FORMAT_VERSION&&vh.blockCount==count&&vh.generation==generation&&vh.entriesCrc==h.entriesCrc&&crc32(v+sizeof(vh),entriesLen)==vh.entriesCrc;} free(v); return valid;
}

bool ConfigStore::readManifest(char bank,ManifestHeader& h,ManifestEntry*& entries,size_t& bytes,Result& r) const{
  entries=nullptr; bytes=0; uint8_t* d=nullptr; size_t n=0;
  if(!readKey(manifestKey(bank),d,n)){r=Result::EMPTY;return false;}
  bytes=n; if(n<sizeof(ManifestHeader)){free(d);r=Result::CORRUPT;return false;}
  memcpy(&h,d,sizeof(h));
  if(h.magic!=MANIFEST_MAGIC||h.formatVersion!=FORMAT_VERSION||h.blockCount>MAX_BLOCKS){free(d);r=Result::VERSION_MISMATCH;return false;}
  size_t elen=(size_t)h.blockCount*sizeof(ManifestEntry); if(n!=sizeof(ManifestHeader)+elen||crc32(d+sizeof(ManifestHeader),elen)!=h.entriesCrc){free(d);r=Result::CORRUPT;return false;}
  if(elen){entries=(ManifestEntry*)malloc(elen);if(!entries){free(d);r=Result::STORAGE_ERROR;return false;}memcpy(entries,d+sizeof(ManifestHeader),elen);} free(d);r=Result::OK;return true;
}

ConfigStore::BankState ConfigStore::inspectBank(char bank,bool apply,Result* result){
  BankState st; ManifestHeader h{}; ManifestEntry* entries=nullptr; size_t metaBytes=0; Result mr=Result::EMPTY;
  if(!readManifest(bank,h,entries,metaBytes,mr)){ if(result)*result=mr; return st; }
  st.present=true; st.generation=h.generation; st.bytes=(uint32_t)metaBytes;
  bool corrupt=false; bool partial=false;
  for(uint8_t i=0;i<h.blockCount;i++){
    st.bytes += (uint32_t)(sizeof(BlockHeader)+entries[i].size);
    Result br; if(!readBlock(bank,entries[i],nullptr,false,br)){corrupt=true;break;}
  }
  if(corrupt){free(entries);if(result)*result=Result::CORRUPT;return st;}
  st.valid=true;
  if(apply){
    for(uint8_t bi=0;bi<_blockCount;bi++){
      const ManifestEntry* found=nullptr;
      for(uint8_t j=0;j<h.blockCount;j++) if(!strcmp(entries[j].name,_blocks[bi].name)){found=&entries[j];break;}
      if(!found){st.missing++;partial=true;continue;}
      if(found->version!=_blocks[bi].version||found->size!=_blocks[bi].size){st.incompatible++;partial=true;continue;}
      Result br; if(!readBlock(bank,*found,_blocks[bi].data,true,br)){free(entries);st.valid=false;if(result)*result=br;return st;}
      st.compatible++;
    }
  }
  free(entries); if(result)*result=partial?Result::PARTIAL:Result::OK; return st;
}

ConfigStore::Result ConfigStore::load(){
  if(!_begun)return _last=Result::NOT_BEGUN;
  Result ra=Result::EMPTY,rb=Result::EMPTY; _a=inspectBank('A',false,&ra); _b=inspectBank('B',false,&rb);
  char bank='-'; if(_a.valid&&_b.valid)bank=_a.generation>=_b.generation?'A':'B'; else if(_a.valid)bank='A'; else if(_b.valid)bank='B';
  if(bank=='-'){_activeBank='-';_generation=0;if(_a.present||_b.present)return _last=Result::CORRUPT;return _last=Result::EMPTY;}
  Result rr; BankState s=inspectBank(bank,true,&rr); if(!s.valid)return _last=rr; _activeBank=bank;_generation=s.generation;return _last=rr;
}

bool ConfigStore::save(){
  if(!_begun){_last=Result::NOT_BEGUN;return false;}
  _a=inspectBank('A',false);_b=inspectBank('B',false);
  uint32_t maxGen=0;if(_a.valid&&_a.generation>maxGen)maxGen=_a.generation;if(_b.valid&&_b.generation>maxGen)maxGen=_b.generation;
  char bank;if(!_a.valid)bank='A';else if(!_b.valid)bank='B';else bank=_a.generation<=_b.generation?'A':'B';
  uint32_t gen=maxGen+1; ManifestEntry entries[MAX_BLOCKS]; memset(entries,0,sizeof(entries));
  // Manifest is the commit marker. Remove the target manifest first so a power loss
  // during block replacement can never make the partially rewritten bank selectable.
  removeKey(manifestKey(bank));
  for(uint8_t i=0;i<_blockCount;i++) if(!writeBlock(bank,i,gen,entries[i])){_last=Result::STORAGE_ERROR;_a=inspectBank('A',false);_b=inspectBank('B',false);return false;}
  if(!writeManifest(bank,gen,entries,_blockCount)){_last=Result::STORAGE_ERROR;_a=inspectBank('A',false);_b=inspectBank('B',false);return false;}
  Result vr;BankState s=inspectBank(bank,false,&vr);if(!s.valid||s.generation!=gen){_last=vr==Result::OK?Result::STORAGE_ERROR:vr;_a=inspectBank('A',false);_b=inspectBank('B',false);return false;}
  _generation=gen;_activeBank=bank;_last=Result::OK;_a=inspectBank('A',false);_b=inspectBank('B',false);return true;
}

bool ConfigStore::erase(){
  Preferences p;if(!p.begin(_ns,false,_partition))return false;bool any=false;any=p.remove("metaA")||any;any=p.remove("metaB")||any;
  for(uint8_t i=0;i<MAX_BLOCKS;i++){char k[8];blockKey('A',i,k);any=p.remove(k)||any;blockKey('B',i,k);any=p.remove(k)||any;}p.end();
  _generation=0;_activeBank='-';_a=BankState();_b=BankState();_last=Result::EMPTY;return any;
}

const char* ConfigStore::resultText(Result r){switch(r){case Result::OK:return "OK";case Result::PARTIAL:return "PARTIAL";case Result::EMPTY:return "EMPTY";case Result::CORRUPT:return "CORRUPT";case Result::VERSION_MISMATCH:return "VERSION_MISMATCH";case Result::STORAGE_ERROR:return "STORAGE_ERROR";case Result::NOT_BEGUN:return "NOT_BEGUN";}return "?";}

void ConfigStore::printStatus(Stream& out) const{
  out.println("CONFIG STORE v0.2");
  out.print("Bank A : ");out.print(_a.valid?"VALID":(_a.present?"INVALID":"EMPTY"));out.print(" gen=");out.print(_a.generation);out.print(" bytes~=");out.println(_a.bytes);
  out.print("Bank B : ");out.print(_b.valid?"VALID":(_b.present?"INVALID":"EMPTY"));out.print(" gen=");out.print(_b.generation);out.print(" bytes~=");out.println(_b.bytes);
  out.print("Active : ");out.println(_activeBank);out.print("Generation : ");out.println(_generation);out.print("Last : ");out.println(resultText(_last));
  out.print("Blocks : ");out.println(_blockCount);for(uint8_t i=0;i<_blockCount;i++){out.print("  ");out.print(_blocks[i].name);out.print(" v");out.print(_blocks[i].version);out.print(" ");out.print(_blocks[i].size);out.println(" bytes");}
}
