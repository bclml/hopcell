# HopCell white paper

December 27, 2026

## Summary

**[Winternet](https://github.com/bclml/winternet)** links different kinds of wireless connection, such as HaLow, LoRa and ham radio, into one network that is separate from the regular internet. **HopCell** is a set of radios and an app that connect to it.

HopCell adds long-range WiFi (HaLow) to an existing MeshCore text network. **Text works at every level. Voice messages and data work wherever towers are linked by HaLow. Live voice is kept for admins in emergencies.**

It needs no internet, cellular service or central server. Ordinary MeshCore users change nothing and can text Winternet users as usual.

The first firmware and Android app are out, tested in simulation but not yet on real radios. Ranges, capacity and solar sizes are estimates until the radio and power tests are done.

## The network has four levels

![Voice and data stay inside the cluster; text goes everywhere (The four levels of the network and what each one carries)](images/levels.png)

A message climbs only as many levels as it needs. HaLow is fast enough for voice and data, so both stop where the HaLow links stop.

## What works at each level

The further a message travels, the slower the link and the fewer the options.

| Feature | Same tower (HaLow) | Same tower cluster (HaLow between towers) | Across the region (LoRa) | No tower in range (LoRa client to LoRa client) |
| --- | --- | --- | --- | --- |
| Private and group text | Yes | Yes | Yes | Yes |
| Public text | Yes | Yes | Yes | Yes |
| Voice message, up to 30 s | Yes | Yes | No | No |
| Public voice message | Yes | Next tower; further by permission | No | No |
| Small file, up to 100 KB, to a person or private group | Yes | Yes | No | No |
| Emergency text | Yes | Yes | Yes | If a responder is close enough |
| Emergency voice message | Yes | Yes | No | No |
| Live voice for admins in an emergency | Yes | Yes, best within 3 tower links | No | No |
| Calls, backups and libraries between neighbours’ own boxes, where the towers’ owners allow it | Yes | Yes, up to 4 towers | No | No |
| Messages held while you are offline | Yes | Yes | If your tower hears them | No |

**There are two kinds of tower.** A **HaLow tower** has HaLow and LoRa, and carries text, voice and data. A **LoRa tower** is an ordinary MeshCore repeater, and carries text only. With no tower of either kind in range, two LoRa radios can still text each other directly if they are close enough.

**There are three kinds of companion.** A companion is the radio a person carries, also called a client. What it can do depends on its radios and on what is in range:

| Companion | HaLow tower in range | Only a LoRa tower in range | No tower in range |
| --- | --- | --- | --- |
| **LoRa only** (any MeshCore companion) | Text, by LoRa | Text | Text, direct only |
| **HaLow only** | Text, voice and data | Nothing | Nothing |
| **LoRa and HaLow** | Text, voice and data | Text | Text, direct only |

Everyone can text each other, whichever companion they have. A HaLow-only companion reaches the region through its tower’s LoRa radio, but **without a HaLow tower it can’t send anything, including an emergency text**. LoRa and HaLow together is the safest choice.

- **Cluster:** a group of HaLow towers linked to each other via HaLow.
- **Getting on Winternet needs a key from an admin.** Each key is tied to one radio’s serial number.
- **People with a LoRa-only companion** get text at every level, but no voice or data.
- **Delivery of text across the region** depends on MeshCore and isn’t guaranteed, including for emergencies. Winternet does not call 911.

## Admins control who gets on

**A radio needs a network key from an admin before it can do anything over HaLow,** including text, listening or the emergency button. The admin makes the key for that one radio, using the serial number set in its chip at the factory. Copied to another radio, the key doesn’t work.

**A banned radio can’t rejoin, even after it is wiped,** because its serial number stays the same. Changed firmware could report a false number, and people can buy another radio, but either one looks new and still needs an admin’s approval.

LoRa-only companions don’t need a key, because they use MeshCore and not HaLow. For the same reason, a ban can’t stop someone from using MeshCore.

## Whoever pays for a tower owns it

**A tower can be locked to its owner’s radio, over USB only.** From then on, only that owner can change its settings or use its relays and sensors. The network’s admins can’t. The owner can take the tower out of the joined networks at any time, without a vote.

**The tower stores no secret that could be stolen from it.** It keeps only the owner’s public key. The matching private key never leaves the owner’s radio, and every order is signed, sealed and tied to a code that works once. There has been no outside security review yet.

**A recovery code protects against a lost radio.** Only the owner can ask the tower for one. The app encrypts it with a password and saves it as a file. With the file and the password, a new radio can take the tower back. Each code works once.

**An owner can back up a tower from their own radio.** One encrypted file keeps all its settings, and puts them back on the same tower or on a new one. It can't give the tower to anyone.

## Small networks join, then decide together

Everyone can start their own small network. When towers come within HaLow reach of each other, both owners are told, and the networks join only if both agree. Either owner can end that link alone.

**Towers announce themselves, so nobody has to connect to find them.** A tower that another tower hears over HaLow shows on the map, and its owner can be asked to join with a tap. Its place also travels over LoRa, once a day at most, so people farther away see it too. Each owner chooses whether to give a tower's place, because everyone who hears it can read it.

**A tower asks its owner before it updates.** New firmware still spreads by itself from tower to tower, and only if the network's owner signed it. But a tower that belongs to someone keeps the new version waiting until that person says yes. The same update also carries the program of the tower's LoRa board, so nobody has to climb up with a cable.

**Once three or more networks are joined, every admin has one equal vote.** Joining another network then takes a vote on each side that has three or more, counted separately. Admins also vote on removing a tower, banning a person everywhere, letting either back in, the HaLow channel, usage limits and the voting rules.

A vote ends at once when 80% say yes or 80% say no. Otherwise it ends after 5 days and passes if 80% of the answers are yes. At least half of the admins must have voted.

**There are two kinds of ban:**

| Ban | Who decides | Where it counts |
| --- | --- | --- |
| From our own towers | The owner or any admin of that network, at once | Only that network’s towers |
| From the whole network | A vote of all admins | Every joined tower |

**Never voted on:** someone’s own tower settings, relays and sensors, private messages, and turning off SOS.

There is no limit on admins, and a network with more of them has more votes, so people should only join networks they trust.

## The towers share a signal map

**The app records how well LoRa and HaLow work while you drive or walk, and the towers keep that map together.** Your radio gives it to a tower over HaLow, the towers copy it from each other, and everyone on the joined networks sees the same colours on their map.

It works like MeshMapper, with the same squares and colours, so the two could be connected later. LoRa and HaLow are kept apart, so you see the coverage of each. A square shows the signal and the day, but not who was there. Sharing can be switched off, and so can the map on a tower.

## Channel width trades range for speed

Where towers are close, a cluster uses one 8 MHz HaLow channel. Spread-out clusters use 1 MHz, which reaches furthest. On an 8 MHz channel, far towers and people drop to a narrower signal and stay connected.

| Width | Range compared with 1 MHz | Lowest speed | Channels in the plan |
| --- | --- | --- | --- |
| 1 MHz | 100% | 0.3 Mbps | 8 |
| 2 MHz | 70-80% | 0.65 Mbps | 4 |
| 4 MHz | 50-63% | 1.35 Mbps | 2 |
| 8 MHz | 35-50% | 2.9 Mbps | 1 |

Across 3 tower links, that is about 12-30 ten-second voice messages a minute at 1 MHz, and about 60 at 8 MHz. Extra messages wait in line. The cost of 8 MHz is that every nearby cluster shares the one channel. All of these figures are calculated, not tested.

## The network picks the path

![The path decides whether you can send voice and data, or only text (How a private message finds its path)](images/path.png)

The sender doesn’t choose a radio. The app shows **Voice** or **Text only** for each contact before anything is sent.

With no HaLow tower in range, a companion with LoRa uses its own LoRa radio. If a LoRa tower is in range, the text goes through it. With no tower at all, it goes direct only, from radio to radio. A HaLow-only companion has to wait until a HaLow tower is in range.

## Emergencies get live voice

![Any member can ask for help; only admins can talk live (Who can send what in an emergency)](images/emergencies.png)

**One press reaches everyone needed.** Holding the emergency button for 3 seconds sends a text at once, then records a voice message of up to 30 seconds. Both go to the admins, the responders the person chose, and every emergency channel that the admins have set up. Voice stays inside the cluster and needs the phone. The text carries on across the region by LoRa.

**Admins are alerted every time,** with who, when, and where if known. If someone abuses it, an admin can revoke their emergency voice and channel messages, for a set time or until restored. They can still send a private emergency text to the admins and their responders. For serious abuse, an admin can ban the radio from their own network’s towers at once. A ban from all joined networks takes a vote.

Towers enforce who may talk live, so modified firmware can’t get around it. An emergency closes after 1 hour unless an admin extends it.

Live voice stays inside one cluster, so each cluster needs at least one admin.

## Technology options at each level

Each level has a chosen technology, and most have an alternative.

| Level | Chosen | Why | Alternative | Status of the alternative |
| --- | --- | --- | --- | --- |
| Phone to companion | Bluetooth | Every phone has it, and ordinary MeshCore apps can connect too | Standalone handheld with its own screen | After version 1 |
| Companion to HaLow tower | HaLow | Fast enough for voice messages and data; WiFi already handles joining and roaming | [LR2021 chip](https://www.semtech.com/products/wireless-rf/lora-plus/lr2021), one radio for text and voice | Range test planned; needs its own voice network |
| Tower to tower | HaLow | One radio type for the whole cluster | [OpenMANET](https://github.com/OpenMANET/firmware), an existing HaLow mesh with push-to-talk | Test tool and fallback; needs at least twice the solar kit |
| Across the region | LoRa with [MeshCore](https://github.com/meshcore-dev/MeshCore) | Already covers the region and reaches much further than HaLow | None | |

**Considered and set aside**

- **[Meshtastic voice](https://meshtastic.org/docs/configuration/module/audio/):** works at 2.4 GHz only.
- **[Reticulum](https://github.com/markqvist/Reticulum):** covers many radio types and is worth studying for later. The licence on its [voice code](https://github.com/markqvist/LXST) bars commercial use and modified versions.
- **DECT NR+ at 1.9 GHz:** the [Canadian rule](https://ised-isde.canada.ca/site/spectrum-management-telecommunications/sites/default/files/attachments/2022/RSS-213-issue2.pdf) read for this paper allows only about 0.16 W, so short range is expected.

## Other networks can plug in, but not the internet

Anything that helps the network may connect through a **gateway**, which speaks both languages. The plan is a **hub**: a Raspberry Pi with the different radios plugged in. One per city may be enough where local repeaters already give coverage, as long as the hubs can reach each other without the internet. The one exception is the regular internet. Every gateway needs a key from an admin and can be banned.

| Candidate | What it would add | Main limit |
| --- | --- | --- |
| Network cable or fibre between towers | Fast voice and text | Towers must be close |
| Directional WiFi dishes between towers | Joins distant clusters, with voice | Clear line of sight and more solar power |
| Ham radio | Text over long distances | No private messages |
| Reticulum | One gateway to many link types | Its internet links must stay off |
| Meshtastic | Text with people who already own those radios | Needs a second LoRa radio |
| Ordinary WiFi at a tower | Any phone or laptop could join | Short range; still needs a key |
| Sensors | Local alerts, such as weather or smoke | Must send rarely |

**Ham radio has strict rules in Canada.** Secret codes aren’t allowed, so a private message can’t cross ham frequencies. Ham stations may only talk to other ham stations, so a certified ham must run the gateway at each end. Its best use is a readable emergency text that leaves the region when nothing else can.

## Solar power decides what stays on

Towers are sized for December. A small ESP32 tower is estimated to average 0.7 W, which needs about a 50 W panel and a 150 Wh battery. A Raspberry Pi 4 tower would need about 290 W and 840 Wh.

As the battery drops, a tower gives up features in this order:

| Battery | Still working | Switched off |
| --- | --- | --- |
| Above 40% | Everything | Nothing |
| 40-25% | Text, private voice messages when the channel is quiet, emergencies | Public voice |
| Below 25% | Holding messages, listening on LoRa for an emergency notice | HaLow, and so all voice and data |
| Nearly empty (10% and less) | Nothing; held messages are saved | The whole tower, until recharged to 25% |

When HaLow goes off, companions with LoRa switch to it and keep texting. HaLow-only companions lose their connection unless another HaLow tower is in range. When an admin declares an emergency, towers that hear the notice turn everything back on for up to 1 hour, unless nearly empty.

The sizes assume 1.1 hours of full sun a day, 60% panel efficiency, double the minimum panel and 7 days of battery. Each site needs its own check.

**Cold is a bigger risk than cloud.** Ordinary lithium batteries must not be charged normally below freezing, so towers need a heated, insulated or cold-rated battery. The sizes above don’t include that yet.

## What still has to be proven

The firmware and the Android app are written and pass their tests with simulated radios and phones. No real radios have been tested yet. In a simulation without real terrain, HaLow reached 67-80% of clients at best, so a companion with both radios is recommended.

**Voice starts out local.** In the same simulation, only 2-6% of random pairs of clients could reach each other by voice with 100 towers, and a typical user could reach 3 to 5 people. That grows as more towers link up. Text reaches wherever MeshCore does.

| Question | Test that answers it |
| --- | --- |
| Is recorded and emergency voice understandable at low data rates? | Voice test on a PC |
| How far does HaLow really reach at each channel width, and can one radio serve clients and link towers? | HaLow tests, starting with OpenMANET |
| Do MeshCore messages pass through a tower under the sender’s own name, with no duplicates? | Passing real MeshCore packets both ways |
| Can HaLow and LoRa share a mast without deafening each other? | Tests with filters, beside a real repeater |
| Could the LR2021 chip replace HaLow? | Side-by-side range test |
| Will a solar tower last through a cloudy, freezing December week? | Outdoor power test |
| What do custom firmware, antennas and MeshCore’s narrow channel need under Canadian rules? | Regulatory check with ISED |

**Version 1** is 3 to 5 towers and an Android app. The planning target is 100 towers and 100 clients.

**The long-term aim** is for Winternet to be an independent network that people can join with whatever device, firmware or app they have, and that works out the best path and features for each. That part is a goal, not yet a design.

## Sources

- [HopCell specification](SPEC.md), version 0.23, including its simulations and power estimates
- [ISED RSS-247 Issue 4](https://ised-isde.canada.ca/site/spectrum-management-telecommunications/en/devices-and-equipment/radio-equipment-standards/radio-standards-specifications-rss/rss-247-digital-transmission-systems-dtss-frequency-hopping-systems-fhss-and-licence-exempt-local), the rules for 902-928 MHz
- [MeshCore bridge commands](https://raw.githubusercontent.com/meshcore-dev/MeshCore/main/docs/cli_commands.md) and [OpenMANET voice](https://openmanet.github.io/docs/comms/how-it-works)
- [LR2021 support in MeshCore](https://mesh101.com/news/post-33-lora-plus-family-complete/)
- Canadian ham rules: [Radiocommunication Regulations, section 47](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-484/section-47.html) and [RBR-4](https://www.ece.unb.ca/petersen/amateur-radio-files/RBR04e-Operating-Standards-2022-Jul.pdf)
