#include "modes.h"
#include "anim.h"

Mode& mode(ModeId id) {
  if (id == ModeId::Clock) return clock_mode();
  if (id == ModeId::Life) return life_mode();
  if (id == ModeId::Battery) return battery_mode();
  if (id == ModeId::Demo) return demo_mode();
  if (id == ModeId::Latch) return latch_mode();
  if (id == ModeId::Sim) return sim_mode();
  if (id == ModeId::Unlock) return unlock_mode();
  if (id == ModeId::About) return about_mode();
  return rng_mode(id);
}

ModeId mode_for_action(DefaultAction a) {
  switch (a) {
    case DefaultAction::Coin: return ModeId::Coin;
    case DefaultAction::BinaryCoinRetired: return ModeId::Coin;
    case DefaultAction::Dice:
    case DefaultAction::TwoDiceRetired: return ModeId::Dice;
    case DefaultAction::Card: return ModeId::Card;
    case DefaultAction::OneInN: return ModeId::OneInN;
    case DefaultAction::Sim: return ModeId::Sim;
    default: return ModeId::Life;
  }
}

const char* action_name(DefaultAction a, uint8_t slot) {
  static char buf[40];
  switch (a) {
    case DefaultAction::Coin: return "flip a coin";
    case DefaultAction::BinaryCoinRetired: return "flip a coin";
    case DefaultAction::Dice:
    case DefaultAction::TwoDiceRetired: return "roll dice";
    case DefaultAction::Card: return "pick a card";
    case DefaultAction::OneInN: return "pick 1 in N";
    case DefaultAction::LifeNewSeed: return "start Game of Life";
    case DefaultAction::Sim:
      snprintf(buf, sizeof buf, "start %s", anim::title(slot));
      return buf;
    default:
      snprintf(buf, sizeof buf, "load Life slot %X", slot & 0x0F);
      return buf;
  }
}
