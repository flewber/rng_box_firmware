#include "modes.h"

Mode& mode(ModeId id) {
  if (id == ModeId::Clock) return clock_mode();
  if (id == ModeId::Life) return life_mode();
  if (id == ModeId::Battery) return battery_mode();
  if (id == ModeId::Demo) return demo_mode();
  if (id == ModeId::Latch) return latch_mode();
  return rng_mode(id);
}

ModeId mode_for_action(GenAction a) {
  switch (a) {
    case GenAction::Coin: return ModeId::Coin;
    case GenAction::BinaryCoin: return ModeId::BinaryCoin;
    case GenAction::Die: return ModeId::Die;
    case GenAction::TwoDice: return ModeId::TwoDice;
    case GenAction::Card: return ModeId::Card;
    case GenAction::OneInN: return ModeId::OneInN;
    default: return ModeId::Life;
  }
}

const char* action_name(GenAction a, uint8_t slot) {
  static char buf[24];
  switch (a) {
    case GenAction::Coin: return "flip a coin";
    case GenAction::BinaryCoin: return "flip a binary coin";
    case GenAction::Die: return "roll a die";
    case GenAction::TwoDice: return "roll 2 dice";
    case GenAction::Card: return "pick a card";
    case GenAction::OneInN: return "pick 1 in N";
    case GenAction::LifeNewSeed: return "start a new Life";
    default:
      snprintf(buf, sizeof buf, "load Life slot %X", slot & 0x0F);
      return buf;
  }
}
