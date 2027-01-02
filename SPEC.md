# HopCell specification

Version 0.24 (draft), 2027-01-01

**[Winternet](https://github.com/bclml/winternet)** links different kinds of wireless connection, such as HaLow, LoRa and ham radio, into one network that is separate from the regular internet. **HopCell** is a set of radios and an app that connect to it. The network's rules and protocol have their own repository. **If the two ever differ, the Winternet repository is right.** HopCell radios include the towers.

HopCell adds long-range WiFi (HaLow) to an existing MeshCore network. It gives clients recorded voice messages and a fast local connection. Live voice is kept for admins in emergencies. Towers are designed to run on solar power.

- **HaLow** (802.11ah) connects clients to towers. It carries **voice messages and text**, and live voice from admins in an emergency.
- **LoRa with MeshCore** joins towers and repeaters over long distances. It carries **text only**.
- **Clients use HaLow whenever a tower is in range, and those with a LoRa radio fall back to MeshCore over it when it isn't.** Either way, each person texts under **their own MeshCore name**.

People use it through the **HopCell app** on their phone, connected by Bluetooth to a **pocket radio** they carry. The app does everything a MeshCore app does and adds a talk button. Ordinary MeshCore users change nothing.

It needs no internet, cellular service, ordinary WiFi network or central hub.

**What the first release does** (2026-12-27). Where it differs from the plan below:

| Topic | In the first release |
|---|---|
| Software | One firmware for towers and radios, and the Android app |
| Voice | Opus at 8 kbps, instead of Codec2. The radio can also have its own microphone and speaker |
| Small files | Up to 100 KB, to a person or a private group, over HaLow only |
| LoRa | A separate RAK4631 running MeshCore's modem firmware |
| Towers | Each joins one other tower, so links form a tree. At most 20 HaLow connections each |
| Low battery | HaLow turns off below 25% and comes back at 35% |
| Own towers | A tower can be locked to its owner's radio. Only that radio changes its settings, its relays and its sensors (5.10) |
| Relays and sensors | Three connections, each a relay or a sensor, off until someone sets them up (5.10) |
| Joined networks | Small networks join when both owners agree. Once three or more are joined, all admins vote on it (5.11) |
| Bulletin board | Up to 40 short notes on a tower, 1 to 30 days each |
| Updates | Signed by the owner, spread from tower to tower and to radios. Automatic updates can be turned off on each device. A tower with an owner asks that owner first, and also updates its LoRa board (5.12). An unsigned file from the app updates only that device |
| Pins | People choose which light, beeper, button, sensor, GPS or switch is on which pin |
| Ready-made messages | 16, each with its own destination, chosen with a rotary switch or knob |
| Signal | Bars that also show whether the radio is registered, and a placement test for new towers |
| Bug reports | The app prepares the log, and the user sends it to GitHub |
| Home radio | One radio for up to 8 people in a house, over the home's own WiFi, each with their own name and key. Off until its owner turns it on (5.15) |
| Neighbour link | The boxes of two neighbours reach each other through their home radios and the towers between them, over HaLow only. Written and simulated after the first release, and off until everyone on the way agrees (5.16) |
| Not included yet | iPhone, tower probation, repeater and room server log-in, notices over MeshCore, plugging in other networks |

**Status of the numbers:** range, capacity and delay are estimates until the radio tests (M1) and simulator (M2) confirm them.

## 1. Fixed decisions

1. HopCell has three pieces of software: **app**, **pocket radio firmware** and **tower firmware**. Every tower runs the same image and has the same role. In this document, a **client** is a companion radio (section 1.1) together with its app. A **pocket radio** is a companion with HaLow.
2. **Towers connect clients over HaLow and pass their text into MeshCore over LoRa.** Voice stays on HaLow.
3. **Each client is its own MeshCore node**, with its own key, name and private messages. A tower passes on a client's packets unchanged and never puts its own name on them.
4. **A client can have LoRa, HaLow, or both** (1.1). Those with both prefer HaLow and use LoRa as the fallback. People with ordinary MeshCore devices keep using LoRa and lose nothing.
5. **No existing repeater has to change.** An owner may choose to turn theirs into a tower (4.3).
6. Clients never relay voice or text for others. The one exception is passing on signed network notices (5.9).
7. **Voice is sent as recorded messages.** Hold the button, speak and let go. In the app you then replay, erase or send it. The radio's own button sends at once. **Only the owner and admins can talk live, and only during an emergency.** HopCell itself has no phone-style calls. The boxes of two neighbours can hold one over the neighbour link, inside its share of the channel (5.16).
8. **Voice never goes over the MeshCore channel.** A 10-second message would take about 6-7 seconds of its shared airtime at every hop.
9. Every client has a **Public** voice channel, selected by default.
10. **Nobody gets on Winternet without a key from an admin.** Each key is tied to one radio (5.4). Without one, a radio can only ask for access: no text, voice, listening or emergency button over HaLow.
11. The owner and admins control keys and permission levels. **A banned radio can't rejoin, even after it is wiped** (5.5). **Winternet can't control who uses MeshCore over LoRa.**
12. A new tower either joins an existing network with approval or creates its own. Networks join when both owners agree, or by a vote of all admins once three or more are joined (5.11).
13. Every device has a unique identity.
14. A new tower joins on probation, and is never made a full tower automatically. This is added after version 1.
15. **Voice stays on HaLow.** It never goes over LoRa.
16. **The app matches the MeshCore app's features** (6.6), under HopCell's own name, icon and artwork. Android comes first, then iPhone.
17. **The pocket radio also works with ordinary MeshCore apps**, for text only.
18. **Emergency text never depends on the phone.** The pocket radio has its own emergency button and GPS. **One press also sends a voice message to every emergency channel** when the phone and a HaLow tower are there. Admins are alerted every time, and can revoke voice and channels for abuse, but never the private text for help (section 7).
19. **Towers run on solar power** (2.1). Every tower feature must fit the winter power budget.
20. **Version 1** is 3-5 towers and the Android app, with everything in this document except what is marked "after version 1". The design target stays at 100 towers and 100 clients.
21. **Anything that helps the network may plug in, except the regular internet** (4.4). This is added after version 1.
22. **One radio can serve a whole household** over the home's own WiFi, each person with their own name and key (5.15). This is an extra option: all other ways to connect stay. It never works over the internet.
23. **Neighbours can link their boxes at home** for calls, backups and a shared library (5.16). Over HaLow only, last in line, and only through towers whose owners allow it.

**Two kinds of tower:** a **HaLow tower** has HaLow and LoRa, and carries voice and text. A **LoRa tower** is an ordinary MeshCore repeater, and carries text only. In this document, "tower" on its own means a HaLow tower, and "repeater" means a LoRa tower.

A **cluster** is a set of towers joined by HaLow links. A tower with no HaLow neighbour is a cluster of one.

### 1.1 Three kinds of companion

| Companion | Radios | HaLow tower in range | Only a LoRa tower in range | No tower in range |
|---|---|---|---|---|
| **LoRa only** | Any MeshCore companion; nothing new to buy | Text, by LoRa | Text | Text, direct only |
| **HaLow only** | Pocket radio without a LoRa radio | Text and voice | Nothing | Nothing |
| **LoRa and HaLow** (recommended) | Pocket radio with both | Text and voice | Text | Text, direct only |

- **Everyone can text everyone else**, whichever companion they have.
- **A HaLow-only companion is still a MeshCore node** with its own key and name. It has no LoRa radio, so its tower sends its packets over LoRa for it.
- **With no HaLow tower, a HaLow-only companion can't send anything, including an emergency text.** The app must say so when it is set up, and show **"Not connected"** whenever it has no tower. HaLow companions don't talk directly to each other.
- **HaLow needs a network key from an admin** (5.4). A LoRa-only companion never joins HaLow, so it needs none.
- **A LoRa-only companion can't send or hear voice**, and towers don't hold messages for it. It works with the HopCell app or any MeshCore app. A HaLow tower hears its texts and passes them to the people on that tower, but doesn't repeat them any further unless it also replaces a repeater (3.3).
- Both pocket radios run the same firmware, which detects whether a LoRa radio is fitted.

Not included: connecting ordinary phones over cellular, web browsing, live conversations between users, live voice between clusters, and calling 911.

## 2. Hardware

| Device | HaLow radio | LoRa radio | Other parts |
|---|---|---|---|
| Pocket radio | 1 module, about 23 dBm | 1 x SX1262, running MeshCore; left out of the HaLow-only version | ESP32-S3 with Bluetooth LE, talk button, emergency button, status lights, buzzer, battery, GPS |
| Tower | 1 module, about 27 dBm | 1 radio on the local MeshCore channel, built in or a connected MeshCore repeater (4.3) | ESP32-S3 (question 2), a 6 dBi HaLow antenna, a LoRa antenna, a filter for each radio, solar panel, battery and charge controller (2.1); GPS optional |

- **The phone supplies the screen, microphone, speaker and voice processing.** The pocket radio needs none of these.
- A standalone handheld with its own screen, microphone and speaker is a later option, after version 1.
- A tower can go anywhere with sun and a good view, including beside a MeshCore repeater. One with mains power keeps a battery as backup.
- **HaLow and LoRa share a band and can deafen each other.** A tower near a repeater needs antenna spacing and a filter. M1c measures how much. **If a tower makes a repeater worse, it moves or turns its power down.** The repeater was there first.
- **A client with both radios uses one at a time.** Its LoRa radio sleeps while HaLow is connected, which saves battery and avoids interference between the two. It wakes when HaLow is lost. Bluetooth to the phone stays on. **Emergency texts are the one exception:** they use both radios, one after the other.
- **Ordinary MeshCore devices have no HaLow radio.** Their owners need a pocket radio, of either version, to use voice. Until then they can text Winternet users as usual.
- One HaLow radio may not be able to serve clients and link to other towers at once. If not, linked towers need a second HaLow module (question 1).
- The exact boards and modules are **not chosen yet**.

### 2.1 Solar power

Sized for December, the worst month: about 1.1 hours of full sun a day, 60% of the panel's rating delivered, double the minimum panel, and 7 days of battery without sun. **These are estimates, not measurements.** Check each site's own winter sun.

| Tower type | Average use | Panel | Battery |
|---|---|---|---|
| **ESP32-S3, HaLow and LoRa** (the plan) | about 0.7 W | about 50 W | about 150 Wh |
| Raspberry Pi Zero 2 W with HaLow | about 1.5 W | about 110 W | about 315 Wh |
| Raspberry Pi 4 with HaLow | about 4 W | about 290 W | about 840 Wh |

- **The tower is an ESP32-S3 unless testing rules it out.** A Linux tower needs at least twice the panel and battery.
- **A second HaLow module** on a linked tower adds to the budget, so it is used only where needed.
- Recorded voice helps: a tower sends a message in a short burst and then only listens. It can also wait a few seconds, which live voice can't.
- Mount the panel steeply so snow slides off.
- **Cold is a bigger risk than cloud.** Ordinary lithium batteries must not be charged normally below freezing, so a long cold spell can stop charging even in full sun. The charge controller needs a temperature cutoff, and each tower needs a heated, insulated or cold-rated battery. **The sizes above don't include a heater or the capacity lost to cold.** M1f must correct them.

**When the battery runs low**

| Battery | The tower does |
|---|---|
| Above 40% | Everything |
| 40-25% | Stops Public voice and relays private voice only when the channel is quiet. Lowers HaLow power if its links allow |
| Below 25% | **Turns HaLow off.** Keeps the messages it holds, and listens on LoRa for an emergency notice (5.9). Clients with LoRa switch to it for text. HaLow-only clients are warned first, then lose their connection unless another tower is in range |
| Nearly empty (10% and less) | Saves its data and shuts down. It restarts by itself once charged to 25% |

- When an admin declares an emergency, towers that hear the signed notice, over HaLow or on the private MeshCore channel, turn everything back on for up to 1 hour, unless nearly empty. Towers can't read private emergency texts, so a text alone doesn't wake them.
- Towers share their battery level with their cluster. Routes avoid weak towers where another exists.
- The owner and admins see each tower's battery, charging and an estimate of days left. A tower warns them before it turns HaLow off.
- A tower that also replaces a MeshCore repeater keeps repeating until it is nearly empty.

## 3. Radio

### 3.1 Rules that shape the design

From ISED **RSS-247 Issue 4**, section 6, for 902-928 MHz:

| | Frequency hopping | Digital (wide, fixed channel) |
|---|---|---|
| Bandwidth | 500 kHz maximum (20 dB) | 500 kHz minimum (6 dB) |
| Channels | 50+, or 25+ if each is 250 kHz or wider | no minimum |
| Time per channel | 0.4 s in 20 s (0.4 s in 10 s if 250 kHz or wider) | no limit |
| Power, conducted / radiated | 1 W / 4 W with 50+ channels; 0.25 W / 1 W with fewer | 1 W / 4 W |
| Power density | - | 8 dBm per 3 kHz |

- HopCell's HaLow radio uses the digital (wide, fixed channel) rules. It does no frequency hopping.
- There is no extra allowance for directional antennas in this band. Radiated power must stay within 4 W (36 dBm).
- **MeshCore settings** are not HopCell's to choose. See question 4 about how its narrow channel fits these rules.
- **HaLow towers:** 27 dBm with a 6 dBi antenna is 33 dBm radiated, or about 2 dBm per 3 kHz over 1 MHz and -7 dBm over 8 MHz. Both are within the limit.
- **The chosen module's certificate allows less than that.** The Quectel FGH100M-H is certified in Canada at up to 1012 mW (30 dBm) radiated on 1 MHz channels and 1272 mW (31 dBm) on 8 MHz. A 6 dBi antenna at 27 dBm goes over it. Until a tower with a bigger antenna is tested and certified, towers use a small one (up to 2.5 dBi at 27 dBm) and reach less far than the estimates here.

### 3.2 Channels

| Radio | Channels | Use |
|---|---|---|
| HaLow, close towers | 1 channel, 8 MHz wide, 920 to 928 MHz | Voice messages, text and emergency live voice, with automatic fallback to narrower signals |
| HaLow, spread-out towers | 7 channels, 1 MHz wide, centred at 920.5 to 926.5 MHz (the chosen module isn't certified at 927.5) | The same, with the longest range |
| LoRa | The local MeshCore channel, 909.000 MHz here | Text between towers, repeaters and clients out of HaLow range, using that network's settings |

- All towers in a cluster share one HaLow channel and width. **8 MHz is the choice where towers are close; 1 MHz is for spread-out clusters.** Each tower's own owner sets it (5.10). Admins can't. Joined networks can vote for a common one, which an owner may decline (5.11).
- **On an 8 MHz channel, each link still uses the width it can manage.** Close towers and clients use the full 8 MHz. Far ones drop to 4, 2 or 1 MHz. Morse Micro's software chooses the width for each packet, but doing this well on an ESP32-S3 while linking towers is unproven (M1a).
- **The cost of 8 MHz:** it fills the whole plan, so nearby clusters share the channel and take turns, including 1 MHz clusters. It also picks up more interference, and a far client at 1 MHz keeps the channel busy about 5 times longer for the same message.
- A second 8 MHz channel at 912-920 MHz would sit only about 3 MHz from the local MeshCore channel, so it isn't planned.
- Neighbouring 1 MHz clusters pick different channels.
- HaLow stays at least 11 MHz above the local MeshCore channel, so filters can separate them.
- MeshCore's frequency and settings must match the local network exactly, or clients can't join it. They are a client setting, so Winternet works in areas that use another channel.
- Check that the chosen HaLow module allows these channels in Canada.
- Each doubling of width costs about 3 dB of signal:

| Width | Range compared with 1 MHz (estimate) | Lowest speed |
|---|---|---|
| 1 MHz | 100% | 0.3 Mbps |
| 2 MHz | 70-80% | 0.65 Mbps |
| 4 MHz | 50-63% | 1.35 Mbps |
| 8 MHz | 35-50% | 2.9 Mbps |

### 3.3 Being a good MeshCore neighbour

The MeshCore channel belongs to everyone using it. HopCell clients and towers:

- behave as standard nodes. Clients don't repeat, and **towers don't repeat other people's traffic unless they replace a repeater**. A hundred extra repeaters would crowd the channel
- send only what a person writes, emergency messages, MeshCore's normal announcements and rare signed notices (5.9)
- never send voice, location updates or status automatically
- say who they are once, 10 to 70 seconds after a radio first has a connection, and every 12 hours: the name only, never the place. That is how people show up in each other's contacts

### 3.4 Voice format

| Use | Codec | Size |
|---|---|---|
| **Voice messages** in a cluster | Opus, about 8 kbps, up to 30 s | About 30 kB; roughly 1.5 s per hop on a weak HaLow link |
| **Emergency live voice** | Codec2 at 1600 bps | One 68-byte packet every 240 ms |

- **Voice messages** are cut into numbered pieces. Missing pieces are resent, so they arrive complete.
- **Live packet:** header 8 bytes (type 1, source 2, call number 2, counter 3), voice 48, end-to-end tag 8, hop tag 4. What is missing in live voice is faded over.
- The **end-to-end tag** lets the receiving client check who is talking. The **hop tag** lets the next radio check the sender before relaying (5.8).
- The app does the recording and voice processing. The pocket radio holds the keys and does the encryption.

## 4. Tower network

### 4.1 Clusters over HaLow

- Towers in HaLow range of each other link up and form a cluster. A link needs 10 dB of spare signal.
- Emergency live voice should cross **3 tower links or fewer. 5 is the limit.** Voice messages can cross any number.
- Each tower measures how busy the HaLow channel is. Voice messages may use up to half of the channel's time and wait their turn beyond that. The neighbour link has a share of its own, which shrinks while messages wait (5.16). **Emergency live voice goes first**, and voice messages pause while it runs.
- **Growth:** more towers in one area share the same airtime, so they don't add capacity by themselves. When a 1 MHz channel stays busy, the towers' owners agree to move to 8 MHz if their links allow. If it is still too busy, split it across channels, which needs a second HaLow module in the towers that join them.
- If two clusters come into HaLow range, they move to one channel when no emergency is active.
- **Clusters are joined for text only**, through MeshCore. Voice stays inside a cluster.

### 4.2 Routing and upkeep

- **Finding neighbours:** towers hear each other's HaLow beacons, check each other's passes, then measure the link.
- **Routing:** each tower shares its link qualities with its cluster. All compute the route with the least total airtime, counting expected resends.
- **Failure:** a neighbour is lost after three missed keepalives. Towers recompute, and messages in progress continue by the new route.
- **Client list:** each tower knows which clients are connected in its cluster. The newest connection wins.
- **Joining clients** choose the tower with the best signal in both directions, and roam when another is clearly better for several checks.
- **Time:** devices need the correct date to check passes. Towers get it from GPS, a neighbour, or an admin's client. After a power cut, a tower carries on from the latest time it is sure has passed: its last saved time, its newest notice or the newest pass it sees. Until GPS, an admin or another tower settles it, an ordinary member's radio may correct it, but by a month at most, so nobody can make everyone's pass look expired.

### 4.3 Passing text between HaLow and MeshCore

MeshCore already has a bridge feature that passes whole packets, unchanged, between two repeaters over a serial cable or ESP-NOW. HopCell adds HaLow as another way to do this.

1. The client builds a normal MeshCore packet, encrypted and signed with its own key where MeshCore does so.
2. Over HaLow it hands the packet to its tower.
3. The tower sends the packet over LoRa **unchanged**. Only the client's own tower does this, so it goes out once.
4. In the other direction, the tower passes MeshCore packets it hears to its HaLow clients.
5. Both sides remember recent packets and drop duplicates.

- **Inside a cluster**, a private message is tried over HaLow first and uses no LoRa airtime if it is confirmed. Channel messages also go out over LoRa, so ordinary MeshCore users see them.
- If the tower's LoRa side fails, the client is told, and switches to its own LoRa radio if it has one. A HaLow-only client can then reach only its cluster.
- Towers can't read private messages.
- **For a hub on a radio's USB cable:** `packets on` prints each MeshCore packet from the tower as `packet <hex>`, and `packet <hex>` hands one to the tower. Private messages stay locked. A tower takes at most 20 packets a minute from one radio.

**Three ways to build a tower**

| Type | How | Effect on MeshCore |
|---|---|---|
| **New tower** (default) | Own LoRa radio that only passes its clients' packets | Doesn't repeat, so adds little traffic |
| **Attached to a repeater** | HaLow box wired to a repeater's serial port. The repeater needs MeshCore's bridge build, with its owner's agreement | Repeater keeps working as before |
| **Combined repeater** | One device with HaLow and MeshCore repeater functions | Replaces a repeater, with its owner's agreement |

### 4.4 Plugging in other networks (after version 1)

This is the job of the [Winternet hub](https://github.com/bclml/winternet/blob/main/HUB.md), a Raspberry Pi with the different radios plugged in. HopCell towers connect to it.

The long-term aim is a new, independent internet that people can join with whatever they have. Other equipment and networks connect through a **gateway**: a tower, or a box wired to one, that speaks both languages.

**Rules for every gateway**

- **No regular internet, ever.** Towers and gateways have no internet connection, and links that run over the internet (VPN, MQTT, web servers) aren't accepted. Winternet can't detect a gateway owner who secretly adds one, so admins approve each gateway and can ban it.
- **A gateway needs its own key from an admin** (5.4), tied to its hardware.
- **Messages from outside are marked** with where they came from, such as "via ham". Winternet can't vouch for the sender's name.
- **A gateway never removes encryption by itself.** If a link can't legally carry private messages, the app says so and the sender chooses whether to send a readable one.
- **Limits apply.** A gateway drops messages it has already carried and stays within a set share of the MeshCore channel, so another busy network can't flood it.
- The app shows what each contact can receive: voice, text or readable text only.

**What could plug in**

| Candidate | What it would add | Main limits | Priority |
|---|---|---|---|
| **Network cable or fibre** between towers | Fast, private link for voice and text | Towers must be close or on the same property; needs surge protection | First |
| **Directional WiFi dishes** (5 GHz) between towers | Joins clusters that HaLow can't reach, with voice | Needs a clear line of sight, and more solar power than a small tower has | First |
| **Ham radio** | Text over long distances, including between regions | See below | Second |
| **Reticulum** | One gateway to many link types; it already runs over LoRa, packet radio, serial and WiFi | Its own addresses and encryption; its internet links must stay off | Second |
| **Meshtastic** | Text with people who already own those radios | Different network and settings, so it needs a second LoRa radio | Second |
| **Ordinary WiFi at a tower** | Any phone or laptop could use a local page, with no special radio | Short range; each person still needs a key | Second |
| **Sensors**, such as weather, water level and smoke | Useful local alerts | Must send rarely, to save airtime | Later |
| **FRS and GMRS walkie-talkies** | Voice with radios people already own | Canadian certification rules appear to limit linking them to other services. Check first | Check first |
| **Satellite** | Reach beyond any tower | The services checked send messages through a company's ground stations. Amateur satellites follow the ham rules | Set aside for now |

**Ham radio in Canada**

A ham can already join Winternet like anyone else, with a normal companion. These rules apply only when a message travels on **ham frequencies**:

| Rule | What it means for Winternet |
|---|---|
| No secret codes (Radiocommunication Regulations, section 47) | **No private messages.** Only text the sender agreed to send readable. Signatures that prove who sent it hide nothing, so they should be fine |
| Ham stations may only talk to other ham stations (section 47) | A certified ham runs the gateway at **both ends**. HopCell radios never transmit on ham frequencies |
| No business messages (section 47) and no payment (section 49) | The gateway operator can refuse any message |
| Others may take part only with a qualified person present and supervising (section 46) | The operator is responsible for what the gateway sends. Check how this applies to an automatic one |
| Below 29.5 MHz, automatic relaying only for signals from someone qualified for those bands (RBR-4, section 11) | On the long-distance HF bands, **the operator approves each message** from other members |
| Call sign at the start and end, and at least every 30 minutes (RBR-4, section 9) | The gateway sends it |
| Maximum signal width: 6 kHz on most HF bands, 30 kHz at 144-148 MHz, 12 MHz at 430-450 and 902-928 MHz (RBR-4, Schedule I) | HF and VHF carry **text only**. The wide bands could carry more, but can't be private and aren't protected from interference |

- **Best use:** a readable emergency text that leaves the region when nothing else can. Hams would pass it by hand or by gateway.
- **Fast ham networks** such as AREDN could link towers with voice, but everything on them must be readable, so ordinary WiFi dishes are the better choice.
- This is a reading of the rules, not legal advice. **Ask ISED before building a gateway** (question 15).

## 5. Identity and registration

### 5.1 Unique identity

- On first start, each pocket radio or tower generates its own signing key pair (Ed25519) using the hardware random generator. **The identity lives in the radio, not the phone**, as with MeshCore, so changing phones doesn't change who you are. MeshCore identities also use Ed25519, so a client should use **one key for both**. That links a person's voice and text contact automatically. M4 must confirm this is safe and works; if not, the client keeps two keys and signs one with the other.
- **Permanent ID:** the first 16 bytes of the SHA-256 of its public key. An accidental duplicate is practically impossible.
- **Short number:** assigned at registration and used on air. Admins get separate number ranges so two can't issue the same one while disconnected. Towers reject duplicates.
- Copying a device means extracting its secret key. Turn on the chip's secure boot and flash encryption. If one ID appears at two distant towers at once, both are flagged to admins.

### 5.2 Owner and admins

- Creating a network generates its **owner key**, which defines the network. Every tower holds only the public half.
- The owner key must be kept off the towers, with an offline backup. If it is lost, no new admins can be appointed.
- The owner key can be on the owner's own pocket radio, or only on a computer. A radio with the owner key also has an admin pass, which it renews by itself.
- The owner signs admin passes. Admins sign client and tower passes.

### 5.3 Permission levels

| Level | Public Local | Public Area | Public Cluster | Emergency live voice | Manage devices |
|---|---|---|---|---|---|
| No key, or banned | nothing | nothing | nothing | nothing | no |
| User | send | listen | listen | listen | no |
| Announcer | send | send | listen | listen | no |
| Broadcaster | send | send | send | listen | no |
| Operator | send | send | listen | listen | no |
| Admin and owner | send | send | send | **talk** | yes |

"Send" means recorded voice messages. Every level with a key can also send private and group voice messages.

Towers check the level on every voice message and every request to talk live. The client firmware is never trusted to enforce it.

### 5.4 Getting a network key

The **network key** is what lets a radio onto Winternet. An admin makes it for one radio, and signs it so it can't be changed. The rest of this document calls it a **pass**.

1. The user picks **Request access** and enters a name and note.
2. The client sends these with its public key and its **hardware ID**, the serial number (MAC address) set in the chip at the factory. Wiping the radio doesn't change it. Its secret key never leaves the device.
3. Towers in the cluster deliver the request to the owner and admins, and hold it if none are connected (up to 7 days). An admin elsewhere can be shown the request in person, or sent the code by text.
4. Both screens show the same 10-character code, derived from the client's public key. The admin compares it in person or by phone.
5. The admin sees whether that hardware ID has been here before, and whether it is banned. A banned radio can't be approved. The admin approves with a level, declines, or bans.
6. The client receives its signed **pass**: hardware ID, permanent ID, short number, name, level, issue date, expiry date, network ID.

**Every time a radio joins a tower**, the tower checks that the pass is signed by an admin, that the radio holds the matching secret key, that its hardware ID matches the one in the pass, and that neither ID is banned.

- **A pass copied to another radio doesn't work.** That radio has neither the secret key nor the right hardware ID.
- **A wiped radio loses its pass** and must be approved again. If it wasn't banned, the admin sees who had it and can give a new pass quickly.
- **Hardware IDs are shown only to admins**, and are kept by towers in scrambled form.

Limits: one open request per device, and at most 5 new requests per tower per hour.

### 5.5 Removing and banning

| | Remove | Ban |
|---|---|---|
| Use it for | A lost radio, or someone leaving | Abuse |
| Can the radio come back? | Yes, with a new pass from an admin | **No**, not even after a wipe |
| Who can do it | Owner or an admin | Owner or an admin |
| Who can undo it | - | Owner only. A ban from the whole joined network ends with a vote (5.11) |

- **A ban covers the radio's hardware ID, permanent ID and pass.** Towers keep the ban list for good and refuse even its access requests. Every ban is logged with the admin's name and reason.
- **What a ban can't stop.** Someone who changes the firmware can make a radio report a false hardware ID, and anyone can buy another radio. Either way it looks like a new radio and **still needs an admin to approve it**, so check who is asking, in person where you can.
- **A ban covers Winternet only.** A banned radio that has LoRa can still use MeshCore, including texting for help. A banned HaLow-only radio can't send anything.
- Later option: radios prepared by the network could carry a secret locked into the chip, which is much harder to fake than a hardware ID.

- The owner or an admin signs a removal or ban, which spreads to all towers in the cluster. Other clusters receive it as a signed notice (5.9). In joined networks it counts on that network's own towers only (5.11).
- Towers then refuse the device. Passes also expire after one year unless renewed.
- **An admin can't remove, ban or revoke another admin.** Only the owner can. No admin can undo an owner's ban.
- **When an admin is removed, the keys that admin approved stop working too.** Otherwise a removed admin could keep letting people in with backdated keys. Those people need a new key from another admin. Bans the admin made before being removed stay.
- Private groups it belonged to get new voice keys and a new MeshCore channel.
- A removed or banned device can still physically transmit, but towers ignore it. **It can still use MeshCore over LoRa**; people can block it on their own clients.
- The network changes its Public voice key after a ban, so a banned radio can't keep listening.

### 5.6 Towers

- **Join:** same request process, approved by the owner or an admin. Once 5.7 is in use, the tower starts on probation.
- **Create:** the installer becomes owner of a new, separate network.
- Removing a tower works like removing a client.
- **An admin only decides who is allowed on the network,** towers included. An admin can't change another person's tower: that is up to its owner (5.10).

### 5.7 Tower probation

Added after version 1. Until then, an approved tower is a full tower.

A tower on probation:

- serves clients and relays messages normally, so it can be judged on real use.
- is used for a route only when no similar full tower exists.
- can't be the referee for live voice unless no full tower is available, and doesn't store pending access requests for others.
- shows admins its uptime, packet loss, link quality, clock accuracy and any complaints.

The owner or an admin makes it a full tower after a review, suggested after 30 days. If nobody reviews it, the tower stays on probation. The owner or an admin can remove it at any time.

### 5.8 Hop keys

- When a client joins a tower, each checks the other's pass and they agree a **session key** (X25519). Neighbouring towers do the same. MeshCore text uses MeshCore's own encryption instead.
- Every packet sent to a tower carries a hop tag made with that key. The tower drops packets that fail, then adds a new tag for the next hop.
- **HaLow's own WiFi password is not relied on.** HopCell's passes decide who gets on. A radio without a valid pass can only send an access request, and the tower drops everything else, **including text**. Clients with a pass have a rate limit on text.
- For broadcasts to clients, the tower uses a **tower key** given to clients with a pass. Any of them could misuse it to forge a broadcast nearby, but towers would not relay the forgery.
- A radio asking for access also agrees a session key, which allows the access request and its answer, and nothing else.
- The hop tag is only 4 bytes to save airtime. Towers drop a sender after repeated failures.

### 5.9 Signed notices between clusters

Clusters share no HaLow link, so changes such as removals must be carried between them.

- A notice is small and signed by the owner or an admin. It can't be forged or altered, so it doesn't matter who carries it.
- **A recorded notice can't be reused.** Each carries its date and a number that only goes up. For each radio, the newest decision wins, so notices can arrive in any order and an old one does nothing. **Bans never expire.** An emergency notice expires after 1 hour, so it can't be replayed to keep towers awake and drain their batteries.
- **By client:** each client keeps recent notices and gives them to any tower it connects to.
- **By MeshCore:** an admin can also send a notice on the network's private MeshCore channel. Towers and clients that hear it use it.
- New passes need no notice. Any tower can check a pass using the owner's public key and the admin's pass.
- Until a notice arrives, a removed or banned device can still connect in a cluster that hasn't heard. Passes also expire after one year.

### 5.10 Your own towers, relays and sensors

Someone who puts up a tower can **lock it to their own radio**. This is separate from the network's owner and admins (5.2).

**Owner of a tower**

- The owner is a radio's public key. It is set with `claim` **over USB only**, so nobody can take a tower from a distance. The tower then shows its 10-character code, and the app shows the same code for that tower before it is first used.
- Only the owner can change its settings, name, relays, sensors and people lists, restart it, or unlock it. A person connected to it by Bluetooth can't, and **neither can the network's admins**.
- There can be one backup owner. An owner can hand the tower over. That empties the people lists and the log.
- **Recovery code.** Only an owner can ask the tower for one: 20 random bytes, sent sealed to the owner's radio, once. The tower keeps only the public key that is made from it, so the code can't be read out of the tower. The app locks the code with the owner's password (Argon2id with 64 MB and 3 rounds, then AES-256-GCM) and saves it as a file.
- A new radio takes the tower back by signing the tower's one-time challenge, its own key and its name with the key made from the code. **The code itself is never sent.** The new radio takes the place of the one that made the code. The backup owner, settings and people lists stay. It also works over USB, where the code is typed.
- A code works once. A new one ends the one before. Handing the tower over, unlocking it or removing an owner ends it too. The other owners are told when a code is made or used.
- **Backup.** An owner can also ask for all settings: name, relays and sensors with their people, pins, Bluetooth code, radio settings, place and choices. They come as the commands that set them, sealed to the owner's radio. The app saves them in a file that is locked the same way as the recovery code. It holds no keys of the tower or the network, no owners and no recovery code, so it can't give a tower away.
- Putting a backup back sends only what is different, after showing it and asking for the phone's fingerprint or PIN. The app takes no other kind of order out of such a file. It works on the same tower or on another one of the same owner.
- If the owner's radio is lost and there is no backup owner and no recovery code, the tower can only be erased over USB. It starts again as a new one.
- A locked tower still relays everyone's messages and SOS.

**Three connections**

- Relay 1, 2 and 3, or Sensor 1, 2 and 3. People choose what is on them and name them. All are off until the tower has an owner and that owner sets them up.
- **A relay** switches on and off, gives a short press of 1 to 10 seconds, or stays on for a set time of up to a day. **It is always off after a restart.**
- **A sensor** is a contact to ground. The owner writes the alert for when it closes and when it opens, chooses who gets it, and sets the shortest time between alerts.
- Each connection has its own list of up to 8 people. The list is in the tower. Taking someone off it counts from the moment the tower confirms it, and any code they still had stops working.
- The tower keeps the last 40 uses, with the name and time. It can also alert its owners at each use.

**How an order is protected**

1. The person's radio asks the tower for a code.
2. The tower answers with a random code that works **once, for 15 seconds, for that person only**.
3. The radio signs the tower's key, the code and the order with its own secret key, and seals it so only that tower can read it.
4. The tower checks the signature, the code and its own list, does it once, and sends a sealed answer.

A recorded, changed or late order does nothing. The app asks for the phone's fingerprint, face or PIN before it uses a relay. Orders go over HaLow, not over LoRa.

**What remains:** someone who holds both your unlocked radio and your phone, or who opens the box and touches the wires. A relay that could hurt someone needs its own safety, such as a gate that stops when it is blocked.

### 5.11 Joining small networks together

Everyone can make their own small network, and small networks join together as they grow into reach of each other. **Both owners have to agree.** Neither ever gets the other's owner key.

**Making a network.** The app makes one on the owner's own radio: the owner key is made there and stays there, with a backup that the owner keeps. A network made with the owner's computer tool can be moved to a radio.

**Joining**

1. Every 6 hours, and when it starts, a tower looks for HaLow towers on every channel. When it finds a new one, it visits it once for up to 20 seconds: each says its name and its network. It doesn't do this in an emergency or below 40% battery.
2. **Both owners are told** that a tower has come into reach. The app shows it on the map, if its owner said where it is.
3. One owner taps **Ask to join**. Their radio signs the request, and their tower hands it over at its next visit.
4. The other owner accepts or refuses. An accepted request carries **both signatures**, so neither owner can invent one.
5. The towers that hear each other then link by themselves, if they use the same HaLow channel. A tower joins one other tower; one whose owner chose its link by hand keeps that one.

**Towers announce themselves, without any connection.**

| | Over HaLow | Over LoRa |
|---|---|---|
| How | Added to the tower's answer when another device scans, in up to two parts of 255 bytes. Not in its beacons, which would cost airtime all day | An ordinary MeshCore advert of a repeater, which repeaters pass on. A field that MeshCore leaves free marks it as a HopCell tower |
| What | The tower's name and key, its network, its place, and how many networks, towers and people are joined | The tower's name, key and place |
| How often | At each scan by others | **Once a day at most**, also after a restart or a new place |
| Signed by | The tower, with the key that its network's owner or an admin approved | The tower |

- A tower's owner sets its place, or none. **A place is public:** everyone who hears the tower can read it. Without a place, the tower is on the list but not on the map.
- A tower heard over HaLow can be asked to join. One heard only over LoRa is shown, but can't be asked: joining needs a HaLow link.
- An announcement is ignored if it is damaged, more than 2 days old, or from a banned tower. A tower not heard for a week is forgotten.
- A tower that its owner took out of the joined networks announces nothing. Below 40% battery or in an emergency, nothing goes over LoRa.

**Once three or more networks are joined, their admins decide together about the next one.** Each side's votes are counted separately:

1. An admin asks to join a network nearby. That starts a vote among all admins of the asking side. It names the other network and says how many networks, towers and people it brings.
2. If it passes, the owner's radio sends the request by itself.
3. If the other side has three or more networks too, its admins vote. If not, its owner answers.
4. After two yeses, the networks are joined. After a no, the same request can't be made again for a week.

A network that has just come into a group is still being introduced: for 7 days, towers that hear of its other links accept them without a new vote, because two groups that join bring all their networks along.

- Networks that are joined to one another, directly or through others, form **one joined network**, of at most 32. Members can use every tower in it, and reach everyone in it.
- **Either owner can end their own link at any time, alone.** If nothing else connects the two, they are separate again. If something does, they stay on the same joined network, but their towers no longer link directly.
- **An owner can leave the joined networks at once, without a vote,** and can take one tower out of them and put it back. Whoever paid for a tower decides about it. That tower then serves only its own network.
- An owner's own settings, relays and sensors stay theirs (5.10). Hardware IDs are not shared: each network scrambles them with its own secret.

**Two kinds of ban**

| | Who decides | Where it counts |
|---|---|---|
| Ban from our own towers | The owner or any admin of that network, at once, without a vote. Also for a person from another joined network | On that network's own towers |
| Ban from the whole network | A vote of all admins | On every tower of the joined network |

After a ban on their own towers, the other owners get a warning with the reason, and decide for themselves. Removing someone works the same way.

**What is decided by vote.** **Every admin of every joined network has one vote,** and all votes count the same. The owner of a network is one of its admins. A spare radio of the owner has no extra vote. The owner's radio signs the list of its admins. **There is no limit on how many there are.** Someone who became an admin less than a day ago can be left out of a new vote.

The list of admins and the vote paper name every admin, so they grow with the network. Each admin is named by 12 bytes of their key, and the owner by the whole key. What doesn't fit in one HaLow message goes in parts of 1,200 bytes that the other side puts together. Memory sets the only bound: by estimate about 1,000 admins in all joined networks together on a tower or radio with extra memory, and about 200 on one without it. A new vote starts only if everyone's answer to it fits. Once a decision is old, a device may keep only its result and not the votes, so a tower that joins later may not learn of it.

| Vote | What happens |
|---|---|
| Join another network, with three or more joined | See above |
| Remove a tower | Every tower in the joined network refuses it. Its owner's other towers stay |
| Ban a person | Every tower refuses their radio |
| Let a tower or person back in | Undoes either of those |
| HaLow channel and width | Towers move to it an hour after the vote. **An owner can keep their own channel**, and then loses the HaLow links. The app warns first |
| Fair-use limits | Voice message 5 to 30 seconds, file 0 to 100 kB, and holding messages 1 to 24 hours. SOS has no limits |
| The voting rules | The three numbers below: 1 to 30 days, 51 to 100% and 50 to 100% |

**Never voted on:** the settings of someone's own tower, relays and sensors, private messages, and turning off SOS.

**How a vote ends**

- It ends at once when **80% of those who may vote** say yes, or 80% say no.
- Otherwise it ends after **5 days**. Whoever hasn't answered is skipped, and it passes if 80% of the answers are yes.
- **At least half of all the admins must have voted**, rounded up, or nothing changes.
- The owner of the tower, or the person it is about, **has no vote on it**. They do count when working out the half. The other admins of that network do vote.
- Who may vote is fixed when the vote starts, and written in it. A network that joins later has no say in it.
- A vote can't be changed once given. Starting a vote counts as a yes.

**How it is protected.** Every request and answer is signed by an owner's key, and every proposal and vote by the admin who gives it. All are checked by every tower and radio by itself. No tower is in charge. The towers pass them on to each other and to people's radios, so all of them come to the same result.

**What remains**

- **A network with more admins has more votes,** and its owner chooses them. Nobody can add admins to a vote that has started. Only join with people you know.
- With two admins, the one who asks can remove the other's tower alone. That does no more than ending the link.
- During its first 7 days in a group, a network with changed radios could bring in others without a vote. The admins can vote its towers out.
- The owner's radio has to be on and near a tower to sign after a vote. With a vote on both sides, joining can take twice 5 days.
- **Votes need firmware 2026.12.27-1 or newer on every tower and radio.** Firmware 7 and 8 named an admin by only 4 bytes of the key. Someone could make a key with the same 4 bytes and vote in that admin's place. The newer firmware doesn't take their votes. What was decided before stays on the devices that know it, but open votes have to start again.
- A banned person who erases their radio looks new. They still need an owner to approve them, and towers they have used before recognise the radio.
- Voice and file limits are kept by each radio. Towers only limit how much one person sends in a minute, because they can't look inside private messages.

### 5.12 Updates

A release names a version, a size and a SHA-256, signed by the network's owner. Towers offer it to each other and to radios, which fetch it in pieces and check it.

**A tower that is locked to its owner asks that owner.**

- It fetches the new version by itself and checks it, but doesn't run it. It passes it on to others in the meantime, so an owner who is away holds up only their own towers.
- It tells its owners, again after a restart, and once a week for as long as it waits.
- Only an order from the owner starts it (5.10). The order names the start of the hash, so a yes never counts for another version.
- An unsigned file, sent from a phone nearby, always waits for the owner and never takes the place of a signed one. The owner's app shows that it isn't signed.
- The owner can let a tower update without asking.
- A tower that nobody has locked follows its own switch, which is on at first.

**The LoRa board's program comes inside the firmware.** Once the new firmware runs, it asks the board for its version over the two wires, and sends the new program if the board's is older.

- The board (RAK4631) puts the new program in the free half of its flash, checks its SHA-256, and only then writes a mark and restarts.
- A small start program, which is never overwritten, copies it into place. If the power fails, it copies again at the next start.
- LoRa packets go first. Nothing is written in an emergency, or at 40% battery or less. After three failures it waits a day between tries.
- A board with MeshCore's own modem, or with the file of HopCell 1.0.8 or older, needs the new file once over USB.
- There is no way back to the board's old program. A new one that starts badly needs USB.

### 5.13 One firmware for radios and towers

The same firmware does both jobs, and its owner chooses which. Before it changes, the board checks its parts:

- **Needed for both:** the HaLow module and the LoRa board. Each must have answered since the last start, not only have its pins chosen.
- **Good to have:** a battery meter and extra memory, and for a radio also a GPS, a microphone, a speaker and an emergency button.

It lists what is missing. Without a needed part it changes nothing, unless its owner says to do it anyway.

### 5.14 The signal map

The app records how well LoRa and HaLow work while its user moves, and the towers keep that map together. It follows MeshMapper's published squares, result kinds and colours, so that the two could be connected later. MeshMapper knows LoRa only, so HaLow squares would stay here. It doesn't use MeshMapper's code or servers.

- **One switch in the app's settings** turns recording on or off, for LoRa and HaLow together. It stays that way after a restart. Nothing has to be started before a drive. It is off until someone turns it on.
- **It needs no tower.** With LoRa only, or with an ordinary MeshCore radio, the map is recorded and shown on the phone.
- **Every phone gets the towers' map by itself,** also one that records nothing: when its radio connects to a tower, and every 10 minutes after that. Only the parts that changed are sent.
- **On the map,** buttons show the LoRa layer, the HaLow layer, or only one's own squares.
- **To save the phone's battery,** it looks for the place every 5 seconds while moving, every 30 seconds after 5 minutes in one place, and not at all after 10 minutes without a radio.
- **Squares** are 0.0009 by 0.00128 degrees, about 100 m. Three by three of them make one of MeshMapper's 300 m squares. A place has one square for LoRa and one for HaLow, and they are never mixed.
- **A square holds** what happened there (two ways, answered, sent, heard, no route, nothing), the best signal, the first bytes of that repeater's key, and the day. It never says who recorded it or at what time.
- **HaLow is not tested, only written down.** The radio tells the phone every 5 seconds whether it is connected to a tower, and how strong. Connected: the square works, with the strength in dBm. Without a tower for 30 seconds, while it has a key and may send: nothing there.
- **Ways to test LoRa:** a short message on its own channel and who passes it on, a question to the repeaters near, one repeater there and back, or only listening. At most one test every 30 seconds, and only after moving 25 m. A square that worked both ways in the last 14 days gets no new message.
- **A tower merges** what it gets, so the order doesn't matter: in one 90-day season it keeps every kind of result and the best signal. A newer season replaces an older one, and a square is dropped after a year.
- **Between towers** a new square goes out at once. Linked towers also compare a check of one sixteenth of the map every 40 seconds, and copy that part only if it differs.
- **The map travels over HaLow only,** never over LoRa. It pauses in an emergency, and at 40% battery or less.
- **Limits:** 3,000 squares on a tower, or 500 on a board without extra memory. The oldest leave first. Each radio can send 240 requests a minute.
- **Trust:** anyone with a key can add squares, true or not. A tower's owner can clear its map or switch it off.
- **Sharing** is a switch in the app. What was recorded while it was off is never sent.

"Sent" and "no route" are in the format but nothing records them yet: a tower would have to report that it heard the test.

### 5.15 One radio for a household

**The idea:** one radio in the house and one tower on the roof. The radio joins the home's ordinary WiFi. People in the house connect to it over that WiFi, and the tower does the long-distance part.

**It is an extra way to connect, and replaces nothing.** Bluetooth, the USB cable and the network address stay and work as before, also on a radio that has this turned on. It is off until the radio's owner turns it on.

**Status:** built, and tested with pretend radios and a simulated phone. Nobody has tried it on a real board yet.

**Connecting**

- **Home WiFi only.** The radio answers devices on the same local network, and nothing from the internet. It makes no connections itself, even where the home's WiFi has internet.
- It uses 2.4 GHz WiFi, with WPA2 or newer when there is a password. The password is never shown again. The board needs the extra memory (PSRAM).
- The app finds the radio by asking everyone on the WiFi, or a person types its address.
- **Up to 8 people at a time** on one radio.
- The Android app only. iPhones and computers would use a page served by the radio, later.

**How it works**

- **The phone runs the radio's own program.** It has its own key, joins the tower itself, and locks everything before it leaves the phone. To the tower, each person is one more radio.
- **The home radio only passes sealed packets on**, inside its own connection to the tower. It can't read them or write in somebody's name.
- Nothing travels this way unless the home radio itself is allowed on that tower.
- **LoRa works too.** If HaLow is lost, each person's text and SOS go out through the home radio's LoRa under their own name. Each phone may send 40 LoRa packets a minute at most.
- **An SOS gives the place of the phone**, not of the radio.
- The tower and the home radio both need this version of the firmware. An older tower doesn't answer, and the app says so.

**Keys and names**

- **The radio keeps its own key**, tied to its hardware as today (5.4).
- **Each person also has their own key and name.** The secret part stays on their own phone.
- A person asks from the app. **The owner or an admin of the tower they ask on approves them.** The tower adds which home radio the request came through, so nobody can leave that out.
- **One approval is for the whole network.** Other towers don't ask again.

**Banning**

- The rules are the same as for radios: an admin can ban a person from their own towers at once, and a ban from the whole joined network takes a vote (5.11).
- **Banning one person doesn't cut off the others in the house.** Banning the home radio stops everyone who uses it.
- **A phone has no hardware ID that can be trusted.** The app makes one up and keeps it, so a new key alone doesn't get a banned person back in. Removing the app's data does, and then they can ask again under another name. Somebody still has to approve them, so check who is asking.

**To find out on real boards**

- How many people one radio can really serve. They share its airtime, and WiFi, Bluetooth and HaLow share its memory.

### 5.16 The neighbour link

**The idea:** several homes in a street have HopCell, and a box for their photos and calls, such as a [YourBook](https://github.com/bclml/yourbook) box. When the internet is out, or was never there, the boxes still reach each other: for **calls, backups, and the library** that people share with each other.

**It is off at first, everywhere.** It replaces nothing, and it isn't a way onto the internet.

**Status:** built, and tested with pretend boxes, radios and towers. Nobody has tried it on a real board yet.

**Who has to agree**

1. **Both neighbours.** Each home radio (5.15) has to have the other. The boxes do this when their owners become friends with a QR code: each box asks its own radio to add the friend's. They can also do it by hand. Until both have, nothing but a small greeting goes out.
2. **The owner of every tower on the way** turns it on for that tower (5.10). Admins can't do it for them.
3. **The network's admins,** as for everything: both radios need their key, and a ban ends it.

**How it goes**

- A box connects to the home radio over the home's own WiFi, as a phone does. It proves that it has the same code as the radio, which never goes over the WiFi from the box. **The box shows the code as a QR code, and the owner's phone scans it and gives it to the radio.** Or the radio makes one to type into the box. One box for each radio.
- **The boxes lock everything themselves** before it gets to the radio. Radios and towers pass on sealed packets of up to 1,336 bytes, named by who they are from and for. **They hold no internet addresses that HopCell could use.**
- On the air they are ordinary HopCell packets, with its session keys and hop tags (5.8). A radio can only send in its own name.
- A tower passes them straight to the other radio, or to the next tower. They cross up to 4 towers. Nothing is kept for somebody who is away, and nothing is sent again: the boxes do that.
- **Never over LoRa,** also when HaLow is lost.
- A tower that doesn't pass it on tells the radio why: its owner hasn't turned it on, it is saving power, or the neighbour is out of reach.

**What it may use.** Every tower counts for itself. Each packet counts twice, as it comes in and goes out on the same channel.

| | At most | For each person |
|---|---|---|
| Calls | Half of the channel | 24 kB a second on the air, enough for one side of a call |
| Everything else | A quarter of the channel. A sixteenth while messages wait for somebody | An even share among those who use it |
| Together | Half of the channel | |

- **It stops in an emergency, and at 40% battery or less.**
- The channel's size is reckoned at its slowest speed (3.2), because the radio doesn't say how fast each link is. So at least about 45 kB a second of backup on an 8 MHz channel, or 1 GB in 6 hours. On a 1 MHz channel it is a tenth of that.
- **A 1 MHz channel is for text, photos and small backups.** One call may fit, but not surely. Streets that want calls need 8 MHz.

**What remains**

- Whoever has the code and is on the WiFi can add neighbours to the radio, up to 8. Each of them still has to add this radio too.
- A tower can't see what is inside. Somebody can call a backup a call, and get a call's share, but no more.
- Towers see which homes talk to each other, when, and how much.
- Winternet can't tell whether a box passes on something from the internet. That breaks the rule in 4.4, and an admin can ban the radio for it.

**To find out on real boards:** see question 16.

## 6. Voice and text

### 6.1 What you can do from where

| Who you are sending to | In your cluster (HaLow) | Across the region (LoRa towers) | No tower of either kind in range (LoRa client to LoRa client) |
|---|---|---|---|
| One person | Voice messages and text | Text | Text, if close enough |
| Private group | Voice messages and text | Text | Text, if close enough |
| Public | Voice messages and text | Text | Text, if close enough |

**Client to client:** two LoRa radios in range of each other can text directly, with no tower at all. This includes emergency texts. Neither one passes messages on for anyone else.

The client shows **Voice** or **Text only** before the user presses the button. It also shows whether it is connected by **HaLow** or **LoRa**. Text works on both, so clients with LoRa can carry on when towers are down.

### 6.2 Voice messages

1. The user holds the talk button, in the app or on the pocket radio, and speaks for **up to 30 seconds**. The phone beeps 5 seconds before the end.
2. In the app, letting go only stops the recording. The user replays it, erases it or sends it. The pocket radio has no screen, so its own talk button sends on release.
3. The tower checks the pass, level and limits, then passes it along over HaLow.
4. The receiving app plays it, or keeps it to play later. In a one-to-one chat the sender sees "Delivered" and then "Played".

- **One message at a time per person.** The next can be sent once the last is delivered or has failed. Public also has a 5-second pause between messages.
- **Auto-play** can be turned on for each chat, so it feels like a walkie-talkie. It is off by default for Public.
- Goal: a 10-second message starts playing within 3 seconds of release, one tower link away on a quiet channel.
- Private and group voice messages are encrypted from client to client. Towers see who is sending, but not the content. Public uses a key that every member has, so treat it as not private.
- The group creator distributes its key, encrypted to each member.
- If part of a group is outside the cluster, the sender sees who can't be reached by voice.

**Small files** travel the same way as voice messages, with these rules:

- **HaLow only.** A file never goes over LoRa.
- **Up to 100 KB** (102,400 bytes). By estimate, that is about 1 second per hop at 1 Mbps and 5 to 6 seconds on a weak link, plus the Bluetooth time at each end.
- **To a person or a private group**, never Public. The name and content are both encrypted. Towers can't read either.
- **Emergencies, text and voice go first.** A file can't be marked as an emergency.
- **Nothing opens by itself.** The person sees the name and size, then chooses to save or share it. The app doesn't show previews.
- **"Delivered" means the other phone has saved it**, not just that the radio has it. A radio keeps the last 3 files until its phone takes them.
- For someone who is away, the tower holds a file for up to 24 hours while it stays switched on. Files may use half of the tower's space for messages, and are the first to go if it fills up. In a group, people who are away can miss a file when space is short.
- A person can have 2 files on the way at once. Each tower accepts about 200 KB per person per minute.
- A photo is made smaller first, and its location and other hidden details are removed. Other files are sent unchanged.
- Towers and radios need firmware 2. An older tower never answers, so the app says the file wasn't sent.

### 6.3 Text messages over MeshCore

- **Path:** HaLow to the tower when in range, otherwise the client's own LoRa radio if it has one, through a LoRa tower if one is in range. With no tower of either kind, it is direct only, client to client. The switch is automatic and the person's name, contacts and messages stay the same.
- Texts are ordinary MeshCore messages **under that person's own MeshCore name**, whichever path they take.
- **One-to-one:** MeshCore private messages, with its own encryption and delivery confirmation.
- **Private groups:** each HopCell group has a matching private MeshCore channel. Members get both keys together.
- **Public:** the local MeshCore Public channel, shared with everyone on that network. The screen shows **"Public - not private"**.
- Messages are limited to about 133 characters.
- Winternet's permission levels don't apply to text. MeshCore gives no message priority over another, but a tower sends its own clients' emergency texts first.
- In MeshCore channels, a sender's name isn't proven: anyone with the channel key can use any name. Private messages don't have this weakness in the same way, so use them when identity matters.
- **Messages for people who are offline:** see 6.7.

### 6.4 Public voice ranges

| Range | Reaches |
|---|---|
| **Local** (default) | Your tower and its direct HaLow neighbours |
| **Area** | Towers within 3 HaLow links |
| **Cluster** | Every tower in your cluster |

Every tower in range must repeat a Public message, which uses battery and channel time, so wide ranges are limited to higher levels. Public can be muted but not deleted.

### 6.5 Voice priority

1. Emergency live voice from admins
2. Emergency voice messages
3. One-to-one voice messages
4. Private group voice messages
5. Public voice messages
6. Small files
7. What neighbours' boxes send to each other (5.16). A call keeps its small share, and the rest waits for everything above

### 6.6 The HopCell app

**Starting point:** HopCell's own app, written with Flutter, with no code from another app. It follows the protocol that MeshCore publishes for its companions. The official MeshCore app doesn't appear to be open source, so its code, artwork and text are not copied.

**Connection:** the pocket radio speaks MeshCore's standard app protocol over Bluetooth for text and settings. Voice uses a separate Bluetooth service that other apps ignore. That is why ordinary MeshCore apps also work with it. Only one app can be connected at a time.

**Main tabs:** Contacts, Channels, Map, Tools and Settings, each on its own. The top of these tabs always shows the signal bars, whether the radio is registered, and whether HaLow and LoRa are each connected. Screens are plain, like the MeshCore app's, with nothing behind the text.

**Matching features**

"Base" means the usual MeshCore apps have it. "Add" means it is extra.

| Area | Features | Status |
|---|---|---|
| Messages | Private messages, delivery status, retries, replies, reactions, unread counts | Base |
| | Search, drafts, quick messages, @mentions | Add |
| Channels | Public, hashtag and private channels, mute, regions | Base |
| | Share by QR code or link, blocked senders, auto-delete after a set time | Add |
| Contacts | Contact list, groups, node discovery, manual path, path view | Base |
| | Favourites, auto-add rules, add by QR code or link, manual announcements to nearby or the whole mesh | Add |
| Map | Live node map with filters, shared locations, **offline maps** | Base |
| | Line of sight between two points, antenna coverage, path trace on the map, sharing to the internet map | Add |
| Repeaters and room servers | Log in, status, settings, command line, remote management | Base |
| | Guest access, neighbour list, access lists | Add |
| Tools | Signal quality tracking, battery | Base |
| | Noise floor, received packet log, ping, sensor readings | Add |
| Settings | Radio settings and power, languages, themes, notifications | Base |
| | Export and import settings and contacts, several pocket radios | Add |

**HopCell additions**

- **Microphone in every contact and channel chat:** hold it to record, and let go to stop. Then replay it, erase it or send it: nothing goes out by itself. It goes only to that person or that group. It is grey when voice can't work there, and tapping it says why.
- **Voice or Text only** beside every contact, and HaLow or LoRa at the top of the screen.
- **Map layers:** HopCell towers, links between them, and places where you have had HaLow signal.
- **Access:** request access, show your code, and see your level. Admins approve, decline and remove people here.
- **My repeaters:** the towers that are locked to this radio, with their relays, sensors, people, settings and log (5.10).
- **Tools:** nearby repeaters, path trace, packet log, background noise, range test, signal map (5.14), LoRa settings scan, duplicate IDs, bulletin board, HaLow link test, quietest HaLow channel, and a week of each tower's battery, sun and signal.
- **Emergency** screen (section 7). Admins also see the alert log, the emergency channel list, and Revoke and Restore.

**Rules**

- All HopCell features are free to use, including remote management.
- Everything except online maps and the internet map works with no internet.
- **Location is private by default.** The app shares your position only when you choose to. Sending it to the internet map, or checking heights online for line of sight, asks first.
- The pocket radio keeps recent unread texts while the phone is away, and the app collects them when it reconnects.
- **Phone locked:** the pocket radio's talk button must work while the app is in the background. Android allows this with a permanent notification. iPhone is stricter, so it needs its own test before the iPhone version is promised.
- Voice plays through the phone's speaker, or a headset if connected. A phone call always interrupts it.

### 6.7 Holding messages for offline people

Towers keep texts and voice messages for their own clients who are out of reach, and deliver them later. A modified MeshCore repeater firmware already does something similar.

- **Who:** clients that have connected to that tower in the last 7 days. The client can turn this off.
- **What:** private messages and the client's private groups. Public messages are not held.
- **Voice messages:** up to 3 per person and about 4 MB per tower in total, roughly 130 full-length messages. The oldest are dropped first.
- **How long:** 24 hours by default, and up to 500 texts per tower. The oldest are dropped first.
- **Delivery:** over HaLow when the client reconnects. Held messages are never resent over LoRa, so they add no traffic to the MeshCore channel.
- **Inside a cluster,** towers pass held messages over HaLow to whichever tower the client connects to next.
- **Privacy:** messages stay encrypted, so the tower can't read them. They are saved to flash storage, so a tower that runs out of battery still has them when it restarts. A removed or stolen tower holds only encrypted messages.
- A MeshCore private message names its receiver by only one byte, so a tower also holds some meant for other people. The client discards what it can't decrypt.
- The sender sees **"Not confirmed"** until the message arrives. Confirmation may come too late for their app to show it, so a message marked failed can still arrive.
- Emergency texts are held too, but are shown with the time they were sent.
- **In the first release** a tower holds MeshCore private texts for people of its network who are away: 24 hours, up to 100 in total and 20 for each person. They are kept in working memory, so a restart loses them.
- **Limit:** a tower can only hold what it hears. This makes delivery more likely, not certain.

## 7. Emergencies

**Asking for help (anyone with a network key)**

LoRa-only companions have no Winternet key. They can still text for help over MeshCore, without the voice message.

**One press does everything.** Hold the emergency button for 3 seconds, on the pocket radio or in the app:

1. The radio buzzes and the **emergency text** goes out at once.
2. If a HaLow tower is in range and the phone is connected, recording starts by itself. The user speaks for up to 30 seconds, and presses again to finish sooner.
3. The **emergency voice message** goes to every emergency channel at the same time, ahead of all other voice messages.
4. **Every admin is alerted** (below).

**Who receives it**

| | Emergency text | Emergency voice message |
|---|---|---|
| All admins, and the responders the user chose | Yes, with location | Yes, if in the same cluster |
| The network's **emergency channels** | Yes, without location | Yes, to members in the same cluster |

- **Admins choose the emergency channels** for the network, such as a dedicated Emergency channel, Public, or a rescue group. A private group receives it only if the sender is a member. Users can add their own groups.
- On these channels an emergency voice message ignores the normal Public range limits and reaches the whole cluster. On Public or a shared Emergency channel it is not private.
- Ordinary MeshCore users on a matching MeshCore channel see the text.
- **Emergency text:** the client sends its name, and location if available, as a private message to each chosen responder **and to the network's admins**, because only an admin can open live voice. The client gets the admins' keys from its towers, and keeps them. **There is no limit on how many admins it calls:** every admin of the network and of those joined with it. It is one message for each, as MeshCore has none for a group of keys. Everyone gets a first one before anyone gets a second, its own network's admins first. The first 8 go out 2 seconds apart, the others 5 seconds apart, so that answers still get through: 100 admins take about 8 minutes a round. Each is repeated until that admin confirms, up to 5 times. It goes by every radio the client has. With LoRa it works without a tower; **a HaLow-only client needs a HaLow tower**. Either way, **MeshCore gives it no priority and delivery isn't guaranteed**.
- **If voice can't be sent**, the text still goes, and the app says that no voice was sent. A LoRa-only companion can send only the text, from the HopCell app.
- **Without the phone,** the pocket radio still sends the emergency text and its GPS location, and shows by light and buzzer when someone confirms. Voice needs the phone, because it has the microphone.
- **A client can only call an admin whose key a tower has told it.** Towers remember up to 128 people and forget admins last, but an admin who hasn't been on the network since the tower last started is not known to a new client.
- A client needs at least one responder or admin saved as a MeshCore contact. It warns the user if there is none.

**Admin alert**

- Every use alerts all admins with a loud alarm that repeats until one of them answers. It shows who, when, where if known, and which channels it reached.
- Admins in other clusters are alerted by the emergency text, so only as reliably as MeshCore delivers it.
- Each use is kept in a log that admins can read: who, when, which channels and which admin answered. The recording itself isn't kept by towers beyond normal delivery (6.7).

**Revoking it for abuse**

- The owner or an admin can **revoke a person's emergency voice and channel messages**, for a set time or until restored.
- The admin gives a reason. The person is told in the app, and can ask for it back. Every revoke and restore is logged with the admin's name.
- **Private emergency texts to admins and chosen responders always stay on**, so a revoked person can still ask for help. They are MeshCore messages, which HopCell couldn't fully block anyway. An admin can silence the alarm for one person, but still sees the text.
- Towers enforce it, so modified firmware can't get around it. It spreads to other clusters as a signed notice (5.9), so a distant cluster may hear late.
- **Wiping the radio doesn't undo a revoke.** It is tied to the hardware ID and carries over to any new pass.
- For serious or repeated abuse, an admin can **ban** the radio from the whole network (5.5).

**Live voice (owner and admins only)**

1. An admin declares an emergency, or answers an emergency message. It ends when an admin closes it, or after 1 hour unless extended.
2. While it is open, admins can hold the button and **talk live** to one person, a group, or everyone in the cluster.
3. Everyone else hears it live and answers with voice messages or text, including the person asking for help.
4. One admin talks at a time, for up to 60 seconds. If two press together, one tower acts as **referee** and picks one. Goal: ready to talk within 0.5 seconds.

- Live voice to one person or a private group is encrypted from end to end. To everyone, it uses the Public key that every member has, so treat it as not private.
- Live voice reaches one cluster only. Other clusters get text. **With no admin in the cluster, there is no live voice**, so each cluster needs at least one admin. The app shows admins which clusters have none.
- Every use of live voice is recorded in the towers' logs: who, when and for how long, but not what was said.

**Limits**

- Each person can send 3 emergency voice messages until a responder or admin answers. Limits also apply per tower.
- **A visitor without a key can't use the emergency button over HaLow.** They need a LoRa companion, or an admin's approval first.
- **The emergency screen must say: "This does not call 911."** Each network should have at least two responders, and each cluster at least one admin, preferably two.

## 8. Security summary

| Threat | Protection | What remains |
|---|---|---|
| Modified client seeks more range or live voice | Towers enforce levels | - |
| Cloned device | Secret key, locked storage, duplicate alert | Skilled physical attack |
| Stolen tower | No owner key on it; remove its pass | It can disrupt its cluster until removed. It can't read private messages, including held ones |
| Recorded transmissions replayed | Counters and session keys; numbered, expiring notices (5.9) | - |
| Fake Public traffic near a listener | Towers check a hop tag before relaying (5.8) | A member could forge a direct broadcast with the Public key |
| Removed person keeps sending voice elsewhere | Signed notices, yearly expiry | A distant cluster may hear late |
| Stranger connects to a pocket radio or tower | Bluetooth pairing with a 6-digit code. Three wrong ones make a new code, and no new phone can pair for an hour | Someone holding both your radio and its code. A stranger nearby can use up the tries, so that you have to wait |
| Lost pocket radio | Remove its pass; it holds no message history beyond unread texts | It could be used until removed |
| Forged or unwanted text | MeshCore's own protection; blocking on the client | Winternet can't enforce its rules on MeshCore |
| Tower battery drained by constant messages | Limits per person and per tower; low-battery steps (2.1) | A determined attacker can still shorten its life |
| False or abusive emergency messages | Every use alerts admins and is logged; admins can revoke voice and channels; limits per person and per tower | Private emergency texts can't be fully blocked |
| Banned radio is wiped and tries to rejoin | The ban covers its hardware ID, and joining needs an admin (5.4, 5.5) | Changed firmware can report a false ID, and people can buy another radio; an admin must still approve either |
| Someone tries to open another person's gate | Only people on the tower's own list, with a signed order and a code that works once (5.10) | Someone holding both an allowed radio and its unlocked phone, or opening the box |
| Someone tries to push out a tower or person that others want to keep | Votes signed by each admin, 80% yes, and at least half voting. An admin is named by 12 bytes of the key, too many to imitate (5.11) | A network with more admins has more votes |
| Someone tries to take over a tower | It is locked to its owner over USB only; admins have no access | Someone with a USB cable at the tower can erase it, but not use its relays as its owner |
| Neighbours' boxes use up the channel | A share for all of them together, and a limit for each person, kept by every tower (5.16) | A tower can't see what is inside, so a backup sent as a call gets a call's share |
| Jamming | Voice and text use different parts of the band | Can't be fully prevented |

Voice encryption: X25519 key agreement and ChaCha20-Poly1305, using an existing, reviewed library. On-air tags are shortened to 8 bytes end to end and 4 bytes per hop.

## 9. Planning target: 100 towers, 100 clients

### 9.1 What a working network looks like

Measured from one radio on an existing regional mesh, over the 7 days to 2026-12-26:

| Item | Measured |
|---|---|
| Repeaters heard | 326 (282 in the last 24 hours) |
| Clients heard | 209 (140 in the last 24 hours); undercounted, since clients announce themselves less often |
| Distance to nearest repeater, from a repeater | 1.2 km typical; 6 km or more for the most isolated 10% |
| Distance to nearest repeater, from a client | 0.4 km typical; 2.6 km or more for the farthest 10% |
| Other repeaters within 10 km | 13 typical, 44 at most |
| Repeaters a public message passes through | 4 typical; 84% take 6 or fewer; 3% take 10 or more (since 2026-10-03) |

Distances use the 304 repeaters and 104 clients that share a believable position. Some positions may be approximate.

What this tells us:

- **About one tower per client is realistic**, so the 100/100 target stays.
- **Towers cluster.** This suits HaLow voice inside the clusters, with MeshCore text between them.
- **MeshCore already joins the region for text**, so Winternet only needs to connect to it.
- **HaLow reaches 67-80% of clients at best** (9.2), so a companion with both radios is recommended.
- **The layout doesn't prove HaLow's range.** Its links were made with LoRa, which reaches much further.

### 9.2 Simulated voice reach

Simulated on 2026-12-26 (scripts in `sims/`) using those positions and three terrain assumptions, tuned to roughly match that network's hop counts. Links need 10 dB of spare signal.

| | 100 towers | All 304 towers |
|---|---|---|
| Clients with voice (HaLow) | 67-80% | 67-80% |
| Two random clients who can reach each other by voice | 2-6% | 3-8% |
| Clients a typical user can reach by voice | 3-5 | 3-9 |
| Clusters of 2 or more towers | 6-9 | 24-32 |
| Towers on their own | 15-18 | 54-94 |

- The 100 towers were chosen for HaLow reach. Text reach is whatever the local MeshCore network gives each client, and isn't simulated here.
- There is no real terrain in this model, and antennas are assumed. Treat it as a comparison, not a coverage promise.

### 9.3 Channel capacity

Simulated for live calls. It shows there is plenty of room for one emergency live call, with voice messages paused. Figures are for all towers that can hear each other on one HaLow channel. The low figure is for weak links, the high one for good links.

| Tower links crossed | Live calls at once, Codec2 1600 | Live calls at once, 16 kbps |
|---|---|---|
| 0 (same tower) | 11-17 | 3-6 |
| 1 | 7-11 | 2-4 |
| 2 | 5-8 | 1-3 |
| 3 | 4-7 | 1-2 |
| 5 | 3-5 | 0-1 |

Assumes voice uses half of the channel's time. Group calls cost more, because every tower with a listener repeats the voice.

**Recorded voice messages**

Ten-second messages per minute, for all towers that can hear each other on one channel. Calculated from airtime, not simulated or tested. Voice uses half of the channel's time.

| Tower links crossed | 1 MHz, weak links | 1 MHz, strong links | 8 MHz, links that can hold it |
|---|---|---|---|
| 0 (same tower) | 30 | 75 | about 150 |
| 1 | 20 | 50 | about 100 |
| 3 | 12 | 30 | about 60 |
| 5 | 8 | 21 | about 40 |

- Six messages a minute is the same as one person talking non-stop.
- Extra messages wait in line. They aren't refused.
- **Wide Public messages are the main load.** Every tower repeats them, so one 10-second message to 100 linked towers takes about 20-50 seconds of airtime in total at 1 MHz.

### 9.4 Design figures

| Item | Figure |
|---|---|
| Emergency live voice delay | about 0.3-0.5 s up to 5 tower links (estimate) |
| Text delay | Set by MeshCore, typically 4 repeaters away from the measuring radio |
| Tower power | about 0.7 W average, 50 W panel, 150 Wh battery (estimate, 2.1) |
| Boards | 100 towers, each with HaLow and LoRa, and up to 100 pocket radios with HaLow and, for most, LoRa |

## 10. Build plan

| Step | Work | Done when |
|---|---|---|
| **M0** | Voice test on a PC: Opus at 6, 8 and 12 kbps for messages; Codec2 1600 with 240 ms gaps at 0, 2, 5 and 10% loss for emergency live voice | Speech is understandable; the message bitrate and highest acceptable live loss are known |
| **M0b** | **OpenMANET test.** Use its existing software on 3 supported boards to try HaLow push-to-talk before writing any firmware. Check first that each radio is certified for Canada and stays at its certified power | Real range, delay and voice quality are known over 1 and 2 links, at 1, 2, 4 and 8 MHz at the same places if the software allows it; whether HaLow does what we need is known before firmware is written |
| **M1a** | **HaLow test, the riskiest part.** Client to tower, tower to tower, and both at once on one module. Compare 1 MHz and 8 MHz channels, with near and far clients together. Reuse M0b results for tower to tower | It is known whether one module can do both, on which processor, and with what range and delay; far clients drop to narrower signals without losing their link; the number of clients one tower can serve is known |
| **M1b** | Pass real MeshCore packets from a HaLow client through a tower's LoRa radio and back, then switch the client between HaLow and LoRa | Texts and confirmations work both ways under the client's own name; no duplicates; switching loses no messages; two clients with LoRa can text each other with every tower off; all three kinds of companion can text each other |
| **M1c** | HaLow and LoRa on one tower, then beside your own MeshCore repeater, with filters | Loss on each radio while the other transmits is known; the repeater is not noticeably worse |
| **M1d** | Pocket radio with Bluetooth, HaLow and LoRa together, passing voice to a phone | 50 voice messages arrive complete; 10 minutes of live voice plays without gaps; the current MeshCore app connects and texts normally |
| **M1f** | **Tower power test.** Measure a test tower idle, busy and in each low-battery step, then run it on a panel and battery outdoors, including below freezing | Average use is known and the sizes in 2.1 are corrected; it restarts by itself after running flat |
| **M1e** | **LR2021 range test.** Two test boards using the chip's fast mode (FLRC), beside HaLow at the same places | Range and packet loss compared with HaLow at a similar speed; its LoRa mode texts normally with the local MeshCore network |
| **A1** | **App, stage 1:** connect it to an ordinary MeshCore radio, check the "Base" list | Every "Base" feature is confirmed |
| **M2** | PC simulator of HaLow clusters using the real positions, terrain, winter sun and M1 results | Voice messages meet the goal in 6.2; emergency live loss within the M0 limit over 3 links; towers last through a cloudy December week |
| **M3** | Voice messages between two phones through one tower, using the microphone in a chat and the radio's button | The 6.2 goal is met; speech understood reliably; works with the Android phone locked; battery life measured |
| **M4** | One tower, 3-5 clients, registration, Public, matching MeshCore contacts and channels | Levels enforced; a radio without a pass gets nothing but an access request; a banned radio is still refused after being wiped; a pass copied to another radio is refused; removal works; packets with a bad hop tag are dropped; one key for both networks is confirmed or replaced |
| **M5** | Three towers linked by HaLow, with roaming | A voice message still arrives after one tower on its route is unplugged |
| **M6** | Two separate clusters, and holding messages (6.7) | Text works between clusters; a removal and a ban made in one reach the other as a signed notice; a client switched off for an hour gets its held messages on reconnecting, with no duplicates |
| **M7** | Private groups and emergencies, including live voice from an admin | All of sections 6 and 7 pass, including an emergency text with the phone switched off; one press sends the text and a voice message to every emergency channel in the cluster, and alerts every admin; a revoked person loses voice and channels but can still text admins; a normal user can't talk live, even with modified firmware |
| **A2** | **App, stage 2:** everything on the "Add" list | Each feature is checked side by side with the current MeshCore app |
| **M8** | Outdoor pilot of version 1, 3-5 towers | Two weeks of use on solar power with logs reviewed; ordinary MeshCore users can text Winternet users normally; no complaints from the MeshCore network |
| **M9** | After version 1: iPhone app, standalone handheld, tower probation | A tower on probation serves people normally, and becomes a full tower only when the owner or an admin says so |

M0, M0b, M1e and A1 can run in parallel. The rest of M1 follows M0b. **A1 needs no new hardware**, only an ordinary MeshCore radio. **Don't order parts for more than a test set until M1a to M1f are finished.**

**If M1a fails:** use a second HaLow module on linked towers, or a small Linux computer. If neither works, each tower becomes its own cluster, with voice on one tower and text everywhere else.

**If M1e goes well:** the pocket radio could use one LR2021 for both text and voice, replacing the HaLow module and the SX1262. Towers would then need one too. That is a redesign to decide on then, because:

- HopCell would have to write its own voice network, though recorded messages make this much easier than live voice: sharing the channel, joining towers, roaming and linking towers. HaLow already provides most of this.
- One chip can't listen for text and carry voice at the same time.
- The speeds with the best range are probably narrower than 500 kHz, so they would need channel hopping to meet the rules in 3.1.

**If M1b fails:** clients send all text by their own LoRa radio, and HaLow carries voice only. A HaLow-only companion could then text only inside its cluster. If the software can't share one processor, the client gets a second small one just for MeshCore. Either way, people keep their own names.

Node positions for M2 come from the mcIRC node database. Keep them out of anything published, since they include people's home locations.

## 11. Open questions

1. **Can one HaLow module serve clients and link to other towers at once?** Not confirmed, but Morse Micro's ESP32 software now has examples for running as an access point, and for doing that while connected to another one. No client limit was found. Its 802.11s mesh is still beta on Linux, and its relay feature for small boards is alpha. M1a decides.
2. **Can an ESP32-S3 run a whole tower?** It is the plan because of solar power, but Morse Micro's ESP32 software is a pre-release, and it must serve clients, link towers, hold messages and run MeshCore. If it can't, the fallback is a Raspberry Pi Zero 2 W running **OpenMANET**, with about twice the panel and battery. OpenMANET lists that board as not fully tested, its GPL 3.0 licence means changes must be shared if the firmware is distributed, and it has no MeshCore link. M1a and M1f decide.
3. **Which boards and modules?** Partly answered. The first firmware is for the Quectel FGH100M-H HaLow module with an Espressif ESP32-S3-WROOM-1, both found in Canada's Radio Equipment List, and the RAK4630 for LoRa (see `firmware/halow/README.md`). Still open: which antennas the HaLow certificate covers, and whether a finished radio with several transmitters needs its own testing.
4. **Regulatory check.** What do custom firmware, higher-gain antennas and two transmitters in one box need in Canada? Also ask which rule covers MeshCore's setup: its fixed 62.5 kHz channel is neither hopping nor 500 kHz wide, so it matches neither column in 3.1. HopCell clients would be transmitting that way too.
5. **Can MeshCore, HaLow and Bluetooth share one ESP32-S3?** The MeshCore and HaLow software are open source (MIT and Apache 2.0), but come from different build systems, and Bluetooth voice adds load. M1b and M1d decide.
6. **How long will the pocket radio's battery last?** Bluetooth and HaLow must stay connected, but recorded voice lets HaLow sleep between messages. Measure in M3.
7. **Is one key for MeshCore and Winternet safe?** Have it reviewed before M4 finishes.
8. **How will MeshCore updates be followed?** Clients and towers must stay compatible as that network changes. Offer the HaLow bridge to the MeshCore project, so HopCell doesn't have to maintain its own copy.
9. **Will the local MeshCore community want this?** Ask before adding towers or changing repeaters.
10. **Can Codec2 go in an iPhone app?** Its LGPL 2.1 licence sets conditions that are harder to meet in Apple's store. Android is simpler. Check before starting the iPhone version.
11. **Which map source?** Offline maps need a provider whose terms allow downloads.
12. **Could one LR2021 chip replace HaLow in the pocket radio?** On paper its fast mode reaches slightly farther than HaLow at similar speeds: about 133 dB of allowed signal loss at 260 kbps, against 129 dB for HaLow at 333 kbps, before antennas. No range test was found. M1e decides.
13. **What does it cost?** There is no price estimate yet for a tower or a pocket radio. Work it out once M1 has picked the parts, before planning beyond the pilot.
14. **Is 8 MHz worth it?** It could carry about 5 times more voice messages where towers are close, but shares one channel with every neighbour. M0b and M1a decide.
15. **What may a ham gateway do?** Ask ISED about automatic gateways, messages written by people without a certificate, and signed but readable texts. Also ask whether FRS and GMRS radios may be linked at all.
16. **How much does the neighbour link really carry?** The shares in 5.16 are reckoned from the slowest speeds, because the radio doesn't tell how fast each link is. Measure a call and a backup on both channel widths, and what they do to the winter power budget.

## 12. Sources

- Ham radio in Canada: [Radiocommunication Regulations, section 47](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-484/section-47.html), with sections 46 and 49, read as search excerpts and not in full; [RBR-4 Issue 3, July 2022](https://www.ece.unb.ca/petersen/amateur-radio-files/RBR04e-Operating-Standards-2022-Jul.pdf), read in full.
- Other networks: [Reticulum](https://github.com/markqvist/Reticulum), [AREDN bands](https://arednmesh.readthedocs.io/en/latest/arednNetworkDesign/frequency_bands.html), [Lacuna satellites](https://www.eoportal.org/satellite-missions/lacuna-constellation), [ISED RSS-210](https://ised-isde.canada.ca/site/spectrum-management-telecommunications/sites/default/files/attachments/2022/RSS-210-Issue10A1.pdf) for FRS and GMRS (search excerpts only; a newer issue exists).
- Network distribution: mcIRC node database and Public channel log, one radio, read 2026-12-26.
- [ISED RSS-247 Issue 4](https://ised-isde.canada.ca/site/spectrum-management-telecommunications/en/devices-and-equipment/radio-equipment-standards/radio-standards-specifications-rss/rss-247-digital-transmission-systems-dtss-frequency-hopping-systems-fhss-and-licence-exempt-local)
- [Semtech SX1262](https://www.semtech.com/products/wireless-rf/lora-connect/SX1262). LoRa sensitivity is calculated with a 6 dB noise figure.
- [Codec2 source](https://raw.githubusercontent.com/drowe67/codec2/main/src/codec2.c)
- WiFi HaLow: [MM8108-M20 datasheet](https://docs.morsemicro.com/datasheets/mm8108-m20-preliminary-data-sheet), [mesh on ESP32-S3](https://community.morsemicro.com/t/can-i-create-a-mesh-network-using-an-esp32-s3-and-a-fgh100maamd/1734)
- HaLow software and modules: [Morse Micro for ESP32](https://components.espressif.com/components/morsemicro/halow), [access point example](https://components.espressif.com/components/morsemicro/halow/examples/softap), [how it picks speed and width](https://docs.morsemicro.com/application-notes/appnote-28-morse-micro-rate-control), [OpenWrt release notes](https://docs.morsemicro.com/software-releases/openwrt-software-release-notes), [module list](https://morsemicro.com/products/modules)
- [MeshCore](https://github.com/meshcore-dev/MeshCore), its [packet format](https://raw.githubusercontent.com/meshcore-dev/MeshCore/main/docs/packet_format.md) and [bridge commands](https://raw.githubusercontent.com/meshcore-dev/MeshCore/main/docs/cli_commands.md)
- App: [official MeshCore app listing](https://apps.apple.com/us/app/meshcore/id6742354151), [meshcore.js](https://github.com/meshcore-dev/meshcore.js)
- OpenMANET: [firmware](https://github.com/OpenMANET/firmware), [how its voice works](https://openmanet.github.io/docs/comms/how-it-works), [range tests](https://openmanet.github.io/docs/range-testing.html)
- LR2021: [Semtech](https://www.semtech.com/products/wireless-rf/lora-plus/lr2021), [MeshCore support](https://mesh101.com/news/post-33-lora-plus-family-complete/). The full datasheet hasn't been read.
- Holding messages: [modified MeshCore repeater](https://github.com/edotassi/MeshCore)
- Cold batteries: [LiFePO4 in the cold](https://relionbattery.com/knowledge/how-do-lifepo4-batteries-perform-in-cold-temperatures)
- Power: [MM8108 product brief](https://morsemicro.com/wp-content/uploads/2025/02/MM8108_Product-Brief-241223.pdf) (HaLow listening current), [Pi Zero 2 W measurements](https://www.cnx-software.com/2021/12/09/raspberry-pi-zero-2-w-power-consumption/), [Canadian winter sun](https://d-central.tech/solar-node-planner/) (general figure). For each site use the [Natural Resources Canada solar maps](https://natural-resources.canada.ca/energy-sources/renewable-energy/photovoltaic-potential-solar-resource-maps-canada).
