#include "modes.h"

Mode& mode(ModeId id) {
  if (id == ModeId::Clock) return clock_mode();
  if (id == ModeId::Life) return life_mode();
  if (id == ModeId::Battery) return battery_mode();
  if (id == ModeId::Demo) return demo_mode();
  if (id == ModeId::Latch) return latch_mode();
  if (id == ModeId::Sim) return sim_mode();
  return rng_mode(id);
}

ModeId mode_for_action(DefaultAction a) {
  switch (a) {
    case DefaultAction::Coin: return ModeId::Coin;
    case DefaultAction::BinaryCoin: return ModeId::BinaryCoin;
    case DefaultAction::Die: return ModeId::Die;
    case DefaultAction::TwoDice: return ModeId::TwoDice;
    case DefaultAction::Card: return ModeId::Card;
    case DefaultAction::OneInN: return ModeId::OneInN;
    default: return ModeId::Life;
  }
}

const char* action_name(DefaultAction a, uint8_t slot) {
  static char buf[24];
  switch (a) {
    case DefaultAction::Coin: return "flip a coin";
    case DefaultAction::BinaryCoin: return "flip a binary coin";
    case DefaultAction::Die: return "roll a die";
    case DefaultAction::TwoDice: return "roll 2 dice";
    case DefaultAction::Card: return "pick a card";
    case DefaultAction::OneInN: return "pick 1 in N";
    case DefaultAction::LifeNewSeed: return "start a new Life";
    default:
      snprintf(buf, sizeof buf, "load Life slot %X", slot & 0x0F);
      return buf;
  }
}
