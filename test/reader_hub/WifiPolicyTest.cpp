#include <gtest/gtest.h>

#include "WifiPolicy.h"

using namespace readerhub;

namespace {

WifiPolicy policy(WifiMode mode, bool paused = false) {
  WifiSettings s;
  s.mode = mode;
  return WifiPolicy(s, paused);
}

}  // namespace

TEST(WifiPolicyTest, ParseWifiSettingsDefaults) {
  for (const char* json : {"", "garbage", "{", "{\"wifi\": \"sometimes\"}", "{\"wifi-idle-off\": -1}",
                           "{\"wifi\": \"always\", \"wifi-idle-off\": \"3\"", "[]"}) {
    const WifiSettings s = parseWifiSettings(json);
    EXPECT_EQ(s.mode, WifiMode::OnDemand) << json;
    EXPECT_EQ(s.idleOffMs, 180000u) << json;
  }
  EXPECT_EQ(parseWifiSettings("{\"wifi-idle-off\": \"3\"}").idleOffMs, 180000u);
  const WifiSettings unknown = parseWifiSettings("{\"wifi\":\"sometimes\",\"wifi-idle-off\":1}");
  EXPECT_EQ(unknown.mode, WifiMode::OnDemand);
  EXPECT_EQ(unknown.idleOffMs, 180000u);
  EXPECT_EQ(parseWifiSettings("{\"wifi-idle-off\": 1e9}").idleOffMs, 180000u);
}

TEST(WifiPolicyTest, ParseWifiSettingsReadsAll) {
  WifiSettings s = parseWifiSettings("{\"wifi\": \"always\", \"wifi-idle-off\": 0.05}");
  EXPECT_EQ(s.mode, WifiMode::Always);
  EXPECT_EQ(s.idleOffMs, 3000u);
  s = parseWifiSettings("{\"wifi\": \"off\", \"wifi-idle-off\": 3.0}");
  EXPECT_EQ(s.mode, WifiMode::Off);
  EXPECT_EQ(s.idleOffMs, 180000u);
  s = parseWifiSettings("{\"wifi-idle-off\": 1, \"wifi\": \"on-demand\"}");
  EXPECT_EQ(s.mode, WifiMode::OnDemand);
  EXPECT_EQ(s.idleOffMs, 60000u);
}

TEST(WifiPolicyTest, FormatRoundTrips) {
  for (WifiMode mode : {WifiMode::Always, WifiMode::OnDemand, WifiMode::Off}) {
    WifiSettings in;
    in.mode = mode;
    in.idleOffMs = 3000;
    const WifiSettings out = parseWifiSettings(formatWifiSettings(in));
    EXPECT_EQ(out.mode, mode);
    EXPECT_EQ(out.idleOffMs, 3000u);
  }
  EXPECT_EQ(formatWifiSettings(WifiSettings{}), "{\"wifi\": \"on-demand\", \"wifi-idle-off\": 3.00}");
}

TEST(WifiPolicyTest, GestureMaySwitchOnInEveryMode) {
  for (WifiMode mode : {WifiMode::Always, WifiMode::OnDemand, WifiMode::Off}) {
    for (bool paused : {false, true}) {
      const WifiPolicy p = policy(mode, paused);
      EXPECT_TRUE(p.maySwitchOn(Actor::Gesture));
      EXPECT_TRUE(p.mayUseNetwork(Actor::Gesture, Radio::Off));
    }
  }
}

TEST(WifiPolicyTest, AutomaticSwitchesOnOnlyOnDemand) {
  EXPECT_TRUE(policy(WifiMode::OnDemand).maySwitchOn(Actor::Automatic));
  EXPECT_FALSE(policy(WifiMode::Always).maySwitchOn(Actor::Automatic));
  EXPECT_FALSE(policy(WifiMode::Off).maySwitchOn(Actor::Automatic));
  EXPECT_TRUE(policy(WifiMode::OnDemand).mayUseNetwork(Actor::Automatic, Radio::Off));
  EXPECT_FALSE(policy(WifiMode::Off).mayUseNetwork(Actor::Automatic, Radio::Off));
}

TEST(WifiPolicyTest, AutomaticUsesConnectedRadioAnyMode) {
  for (WifiMode mode : {WifiMode::Always, WifiMode::OnDemand, WifiMode::Off}) {
    EXPECT_TRUE(policy(mode).mayUseNetwork(Actor::Automatic, Radio::Connected));
  }
}

TEST(WifiPolicyTest, AutomaticInAlwaysJoinsWhenNotConnected) {
  EXPECT_TRUE(policy(WifiMode::Always).mayUseNetwork(Actor::Automatic, Radio::On));
  EXPECT_FALSE(policy(WifiMode::Always).mayUseNetwork(Actor::Automatic, Radio::Off));
}

TEST(WifiPolicyTest, IdleSwitchesOffAfterIdleOnQuietScreens) {
  for (Screen screen : {Screen::SyncFriendly, Screen::Reading}) {
    WifiPolicy p = policy(WifiMode::OnDemand);
    p.useStarted(1000);
    p.useEnded(2000);
    EXPECT_EQ(p.tick(2000 + 179999, Radio::Connected, screen, true), RadioAction::None);
    EXPECT_EQ(p.tick(2000 + 180000, Radio::Connected, screen, true), RadioAction::SwitchOff);
    EXPECT_EQ(p.tick(2000 + 180000, Radio::On, screen, true), RadioAction::SwitchOff);
    EXPECT_EQ(p.tick(2000 + 180000, Radio::Off, screen, true), RadioAction::None);
    EXPECT_EQ(p.tick(2000 + 180000, Radio::Connected, screen, false), RadioAction::None);
  }
}

TEST(WifiPolicyTest, IdleWaitsOnBusyScreens) {
  WifiPolicy p = policy(WifiMode::OnDemand);
  p.useEnded(0);
  EXPECT_EQ(p.tick(10000000, Radio::Connected, Screen::Busy, true), RadioAction::None);
}

TEST(WifiPolicyTest, IdleNeverInAlways) {
  WifiPolicy p = policy(WifiMode::Always);
  p.useEnded(0);
  EXPECT_EQ(p.tick(10000000, Radio::Connected, Screen::SyncFriendly, true), RadioAction::None);
}

TEST(WifiPolicyTest, NoIdleWhileInUse) {
  WifiPolicy p = policy(WifiMode::OnDemand);
  p.useStarted(0);
  EXPECT_EQ(p.tick(10000000, Radio::Connected, Screen::SyncFriendly, true), RadioAction::None);
  p.useEnded(10000000);
  EXPECT_EQ(p.tick(10000001, Radio::Connected, Screen::SyncFriendly, true), RadioAction::None);
}

TEST(WifiPolicyTest, UsbDriveSwitchesOff) {
  for (WifiMode mode : {WifiMode::Always, WifiMode::OnDemand, WifiMode::Off}) {
    WifiPolicy p = policy(mode);
    EXPECT_EQ(p.tick(0, Radio::Connected, Screen::UsbDrive, false), RadioAction::SwitchOff);
    EXPECT_EQ(p.tick(0, Radio::On, Screen::UsbDrive, true), RadioAction::SwitchOff);
    EXPECT_EQ(p.tick(0, Radio::Off, Screen::UsbDrive, false), RadioAction::None);
  }
}

TEST(WifiPolicyTest, OffSwitchesOffNowOrAfterUse) {
  WifiPolicy now = policy(WifiMode::OnDemand);
  EXPECT_EQ(now.setMode(WifiMode::Off, Radio::Connected), RadioAction::SwitchOff);
  EXPECT_EQ(now.setMode(WifiMode::Off, Radio::Off), RadioAction::None);

  WifiPolicy later = policy(WifiMode::OnDemand);
  later.useStarted(0);
  EXPECT_EQ(later.setMode(WifiMode::Off, Radio::Connected), RadioAction::None);
  EXPECT_EQ(later.tick(1, Radio::Connected, Screen::SyncFriendly, true), RadioAction::None);
  later.useEnded(2);
  EXPECT_EQ(later.tick(2, Radio::Connected, Screen::SyncFriendly, true), RadioAction::SwitchOff);
}

TEST(WifiPolicyTest, OffFollowsIdleRuleForManualSync) {
  WifiPolicy p = policy(WifiMode::Off);
  p.useStarted(1000);
  p.useEnded(2000);
  EXPECT_EQ(p.tick(2000 + 179999, Radio::Connected, Screen::SyncFriendly, true), RadioAction::None);
  EXPECT_EQ(p.tick(2000 + 180000, Radio::Connected, Screen::SyncFriendly, true), RadioAction::SwitchOff);
  EXPECT_EQ(p.tick(2000 + 180000, Radio::Connected, Screen::SyncFriendly, false), RadioAction::None);
}

TEST(WifiPolicyTest, NoNetworkPausesAutomatic) {
  for (WifiMode mode : {WifiMode::OnDemand, WifiMode::Always}) {
    WifiPolicy p = policy(mode);
    p.automaticNoNetwork();
    EXPECT_TRUE(p.paused());
    EXPECT_FALSE(p.maySwitchOn(Actor::Automatic));
    EXPECT_FALSE(p.mayUseNetwork(Actor::Automatic, Radio::On));
    EXPECT_FALSE(p.mayUseNetwork(Actor::Automatic, Radio::Off));
    EXPECT_TRUE(p.mayUseNetwork(Actor::Gesture, Radio::Off));
  }
}

TEST(WifiPolicyTest, NoPauseInOff) {
  WifiPolicy p = policy(WifiMode::Off);
  p.automaticNoNetwork();
  EXPECT_FALSE(p.paused());
}

TEST(WifiPolicyTest, ManualLiftsPause) {
  WifiPolicy p = policy(WifiMode::OnDemand, true);
  p.manualSync();
  EXPECT_FALSE(p.paused());
  EXPECT_TRUE(p.maySwitchOn(Actor::Automatic));
}

TEST(WifiPolicyTest, ModeChangeLiftsPause) {
  WifiPolicy p = policy(WifiMode::OnDemand, true);
  p.setMode(WifiMode::Always, Radio::On);
  EXPECT_FALSE(p.paused());
  p.automaticNoNetwork();
  p.setMode(WifiMode::Off, Radio::Off);
  EXPECT_FALSE(p.paused());
}

TEST(WifiPolicyTest, ConnectedElsewhereLiftsPause) {
  WifiPolicy p = policy(WifiMode::OnDemand, true);
  p.connectedElsewhere();
  EXPECT_FALSE(p.paused());
}

TEST(WifiPolicyTest, BootJoinInAlwaysEvenPausedAndLifts) {
  WifiPolicy p = policy(WifiMode::Always, true);
  EXPECT_EQ(p.atBoot(), RadioAction::SwitchOn);
  p.bootJoinSucceeded();
  EXPECT_FALSE(p.paused());
  EXPECT_EQ(policy(WifiMode::OnDemand).atBoot(), RadioAction::None);
  EXPECT_EQ(policy(WifiMode::Off).atBoot(), RadioAction::None);
}

TEST(WifiPolicyTest, AlwaysSwitchesBackOnWhenQuiet) {
  WifiPolicy p = policy(WifiMode::Always);
  EXPECT_EQ(p.tick(0, Radio::Off, Screen::SyncFriendly, false), RadioAction::SwitchOn);
  EXPECT_EQ(p.tick(0, Radio::Off, Screen::Reading, false), RadioAction::SwitchOn);
  EXPECT_EQ(p.tick(0, Radio::On, Screen::Reading, false), RadioAction::None);
  WifiPolicy q = policy(WifiMode::OnDemand);
  EXPECT_EQ(q.setMode(WifiMode::Always, Radio::Off), RadioAction::SwitchOn);
}

TEST(WifiPolicyTest, AlwaysLeavesRadioOffOnBusyScreens) {
  WifiPolicy p = policy(WifiMode::Always);
  EXPECT_EQ(p.tick(0, Radio::Off, Screen::Busy, false), RadioAction::None);
}

TEST(WifiPolicyTest, PauseFlagNeedsMagic) {
  EXPECT_FALSE(pauseFlagValid(0));
  EXPECT_FALSE(pauseFlagValid(0xDEADBEEF));
  EXPECT_FALSE(pauseFlagValid(PAUSE_FLAG_MAGIC ^ 1));
  EXPECT_TRUE(pauseFlagValid(PAUSE_FLAG_MAGIC));
}

TEST(WifiPolicyTest, WifiLevelHasHysteresis) {
  EXPECT_EQ(wifiLevel(0, 0), 0);  // no reading
  EXPECT_EQ(wifiLevel(-50, 0), 3);
  EXPECT_EQ(wifiLevel(-65, 0), 2);
  EXPECT_EQ(wifiLevel(-80, 0), 1);
  EXPECT_EQ(wifiLevel(-59, 2), 2);  // just past -60: not yet up
  EXPECT_EQ(wifiLevel(-56, 2), 3);
  EXPECT_EQ(wifiLevel(-62, 3), 3);  // just under -60: not yet down
  EXPECT_EQ(wifiLevel(-64, 3), 2);
  EXPECT_EQ(wifiLevel(-90, 3), 1);
}
