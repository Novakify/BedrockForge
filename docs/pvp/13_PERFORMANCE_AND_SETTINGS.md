# 13 · Ping, FPS, input and settings (Windows + RTX 4060)

| Factor | Effect on fights | Worth it? |
|---|---|---|
| **Ping (average)** | You see the opponent about ½ RTT plus interpolation in the past. Their hits reach you late, and your JR has to lead more | **High.** Play your nearest Hive region. Wired ethernet beats Wi-Fi |
| **Jitter / packet loss** | Ruins JR prediction and spacing (the rhythm wobbles). Worse than steady high ping | **High.** Ethernet; stop downloads/streams during games |
| **Server tick (50 ms)** | Caps the precision of every mechanic | Fixed |
| **FPS** | Smoother tracking and less input-to-photon delay. Above roughly 2× your refresh rate the return is small | Med. Cap a little above your refresh rate for even frame pacing |
| **Frame pacing (stutter)** | Spikes break tracking more than low average FPS does. Bedrock Forge's own logs showed 200 ms–5 s hitches on some days | **High.** Fix the hitches before chasing average FPS. Turn off heavy RF effects in competitive games |
| **VSync** | Adds latency | Off. Use G-Sync / adaptive sync if your monitor supports it, with an FPS cap 3 below refresh |
| **Refresh rate** | 144–240 Hz makes tracking much easier than 60 Hz | High if you have the monitor |
| **NVIDIA Reflex / low latency mode** | Bedrock doesn't support Reflex. The "Low Latency Mode = On" driver setting can shave a little | Low–Med |
| **Mouse polling 1000 Hz** | 1 ms input granularity. Higher rates are placebo for Minecraft | Set 1000 Hz |
| **DPI / sensitivity** | Preference. Creators use about 800 DPI at 14–17 in-game | Pick one, keep it 30 days |
| **Mouse debounce** | ≥ 10 ms is the Hive rule. Higher stops chatter | Keep the default; raise it if the switch chatters |
| **FOV** | 80–110 is common. Higher sees more but makes targets smaller | Preference; **dynamic FOV OFF** |
| **Render distance** | Barely affects fights; costs FPS | 8–12 chunks |
| **Graphics** | Fancy features cost frame time | Turn off ray tracing and heavy shaders in competitive games |
| **Windows** | Game Mode on, power plan High Performance, keep background apps down | Small but free |
| **Fullscreen** | Exclusive / borderless with low-latency flip model | Small |
| **Keyboard** | Any normal keyboard is fine; rollover matters for W+A+space+click | Low |

**Placebo or not worth the money:** 4000–8000 Hz polling, "FPS boost" packs (beyond simpler textures), registry tweak bundles, VPNs (unless your ISP routes badly).
**Concrete Bedrock Forge note:** for Hive competitive play, make a "Competitive" profile that disables World FX, Radiance, bokeh, motion blur and anything not on Hive's allowed list (17).
