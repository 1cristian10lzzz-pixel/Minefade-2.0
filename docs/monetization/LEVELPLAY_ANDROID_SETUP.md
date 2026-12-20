# Minefade 1.0 — LevelPlay Android monetization

## Current integration decision

Minefade 1.0 is a native Android application (Java activity + C++/OpenGL ES + Rust gameplay core), not a Unity Editor project. Integrate the **Android** LevelPlay SDK directly; do not add the Unity Editor package or Unity scene components.

The current official Unity Grow Android integration guide lists:

- Maven repository: `mavenCentral()`
- Dependency: `com.unity3d.ads-mediation:mediation-sdk:9.8.0`
- Initialization: `LevelPlay.init(context, new LevelPlayInitRequest.Builder(appKey).build(), listener)`
- Create/load ad objects only after `onInitSuccess`.

Official references:
- https://docs.unity.com/en-us/grow/levelplay/sdk/android/sdk-integration
- https://docs.unity.com/en-us/grow/levelplay/sdk/android/rewarded-ads-integration
- https://docs.unity.com/en-us/grow/levelplay/sdk/android/interstitial-integration
- https://docs.unity.com/en-us/grow/levelplay/sdk/android/banner-integration

## Account values still required

Do not guess or commit placeholders as live credentials. The LevelPlay dashboard must provide:

- Android App Key
- Rewarded Ad Unit ID
- Interstitial Ad Unit ID
- Banner Ad Unit ID (only if a banner placement is approved for the UI)

These identifiers are app configuration, not passwords. Do not commit payout, tax, identity, or account-login data.

## Planned Minefade placement policy

1. Rewarded: explicit player action from a reward screen; grant the reward only from the SDK's reward-earned callback, never merely because the ad closed.
2. Interstitial: only at safe transitions (for example, after leaving a world and returning to a menu), never during active gameplay, world loading, pause overlays, or touch interactions.
3. Banner: disabled by default in gameplay; consider only in non-interactive menu surfaces after confirming layout and policy suitability.
4. If initialization/loading fails or the device is offline, the game continues normally and no reward is granted.
5. Add consent/privacy handling before SDK initialization where required for the app's audience and distribution regions.
6. Use LevelPlay's integration test suite and test devices/test ads before enabling live traffic. Never click live ads during testing.

## Integration status

- [x] Correct repository and native Android architecture identified.
- [x] Official Android SDK version and initialization API checked.
- [ ] App Key and ad-unit IDs supplied from the publisher dashboard.
- [ ] SDK dependency and native lifecycle integration.
- [ ] Rewarded/interstitial/banner UI hooks and reward verification.
- [ ] Consent/privacy configuration.
- [ ] Device integration test and release verification.

The implementation is intentionally not marked complete until the dashboard identifiers and a real device test are available.
