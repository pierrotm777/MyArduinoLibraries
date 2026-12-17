#pragma once
#include "RculEspNowTypes.h"
namespace RculEspNow { namespace StatusInfo {
// STATUS reste de 20 octets. Les bits 0..2 Sound historiques sont conserves.
enum Flag : uint16_t {
  Rcul1Missing=1u<<0, Rcul2Missing=1u<<1, SdNotReady=1u<<2,
  RuntimeKnown=1u<<3, RuntimeRunning=1u<<4,
  SxKnown=1u<<5, SxPresent=1u<<6, SxEnabled=1u<<7,
  CommandLossCounter=1u<<8, SdKnown=1u<<9,
  RoleKnown=1u<<10, Master=1u<<11,
  RxQueueOverflow=1u<<12, VirtualInput=1u<<13,
  Extended=1u<<15
};
// Somme des trous CONTROL uniquement ; STATUS/ACTION/ACK restent en diagnostic.
template<class LinkType> uint16_t commandLoss(const LinkType& link) {
  uint32_t total=0;
  for(uint8_t i=0;i<link.lossSourceCount();++i){
    typename LinkType::LossBySource loss{};
    if(link.lossSource(i,loss) && (loss.packetType==(uint8_t)PacketType::ControlSbus || loss.packetType==(uint8_t)PacketType::RculDemo)){
      if(loss.estimatedLost>=65535u-total)return 65535;
      total+=loss.estimatedLost;
    }
  }
  return (uint16_t)total;
}
} }
