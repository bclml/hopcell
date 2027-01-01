# HopCell app

The HopCell app for Android, written for HopCell. It also works with ordinary MeshCore companions, using [MeshCore's own app protocol](https://github.com/meshcore-dev/MeshCore).

Get it from the [latest release](https://github.com/bclml/hopcell/releases/latest). How to use it is in the [wiki](https://github.com/bclml/hopcell/wiki/The-phone-app).

| File | What it does |
|---|---|
| `lib/radio/` | The connection, MeshCore's messages, and what the phone saves |
| `lib/link.dart` | Talks to HopCell radios: voice, files, status |
| `lib/home.dart` | The tabs: Contacts, Channels, Map, Tools and Settings |
| `lib/contacts.dart`, `channels.dart`, `map.dart`, `tools.dart`, `settings.dart` | One file for each tab |
| `lib/chat.dart` | A conversation |
| `lib/connect.dart` | Find your radio |
| `lib/home_radio.dart`, `radio/home.dart`, `native/home.cpp` | One radio for the whole house. The phone runs the radio's own program from `core/` |
| `lib/neighbours.dart` | The neighbour link, between the boxes of two homes |
| `lib/cards.dart` | Sharing contacts and channels by QR code or link |
| `lib/remote.dart` | Signing in to repeaters and rooms |
| `lib/screens.dart` | Signal, access, pins, updates and the emergency button |
| `lib/boxes.dart`, `box_screens.dart`, `tower_backup.dart`, `recovery.dart` | Your own repeaters: relays, sensors, backup and recovery code |
| `lib/networks.dart` | Your network, joining others, votes and bans |
| `lib/signal_map.dart`, `tower_tools.dart` | The signal map, and the tools for towers |
| `lib/voice.dart`, `opus.dart`, `files.dart` | Voice messages and small files |
| `lib/update.dart` | Updates the app |
| `lib/look.dart` | Colours, lettering and shapes |
| `android/` | Bluetooth, USB, notifications and installing updates, in Kotlin |
| `test/` | Opens every screen with a pretend radio |
| `fonts/get.sh`, `icon/make.py` | Fetch the Barlow font, draw the icon |

## Build it

With Flutter 3.47.9, Java 17, and Python with Pillow:

```
cd app
bash fonts/get.sh
python icon/make.py android/app/src/main/res
flutter pub get
flutter build apk --release
```

## Licences

HopCell's own files are MIT. Opus is under the BSD licence. The Barlow font is under the SIL Open Font Licence, which is included in the app.
