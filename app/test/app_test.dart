// Opens every screen with a pretend radio, so a crash is caught before anyone installs it.
// The pictures are used in the wiki. Everything in them is made up.
import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:math';
import 'dart:typed_data';

import 'package:crypto/crypto.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_localizations/flutter_localizations.dart';
import 'package:flutter_map/flutter_map.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:hopcell/air.dart';
import 'package:hopcell/backup.dart';
import 'package:hopcell/box_screens.dart';
import 'package:hopcell/boxes.dart';
import 'package:hopcell/cards.dart';
import 'package:hopcell/chat.dart';
import 'package:hopcell/connect.dart';
import 'package:hopcell/contacts.dart';
import 'package:hopcell/data_dot.dart';
import 'package:hopcell/files.dart';
import 'package:hopcell/device.dart';
import 'package:hopcell/home.dart';
import 'package:hopcell/home_radio.dart';
import 'package:hopcell/knob_screens.dart';
import 'package:hopcell/knobs.dart';
import 'package:hopcell/link.dart';
import 'package:hopcell/look.dart';
import 'package:hopcell/main.dart';
import 'package:hopcell/map.dart';
import 'package:hopcell/map_things.dart';
import 'package:hopcell/map_tools.dart';
import 'package:hopcell/tower_backup.dart';
import 'package:hopcell/message_tools.dart';
import 'package:hopcell/networks.dart';
import 'package:hopcell/recovery.dart';
import 'package:hopcell/notices.dart';
import 'package:hopcell/old.dart';
import 'package:hopcell/person_tools.dart';
import 'package:hopcell/place.dart';
import 'package:hopcell/places.dart';
import 'package:hopcell/radio/frames.dart';
import 'package:hopcell/radio/home.dart';
import 'package:hopcell/radio/pipe.dart';
import 'package:hopcell/radio/radio.dart';
import 'package:hopcell/radio/reactions.dart';
import 'package:hopcell/radio/saved.dart';
import 'package:hopcell/range.dart';
import 'package:hopcell/remote.dart';
import 'package:hopcell/safety.dart';
import 'package:hopcell/screens.dart';
import 'package:hopcell/settings.dart';
import 'package:hopcell/signal_map.dart';
import 'package:hopcell/terrain.dart';
import 'package:hopcell/tools.dart';
import 'package:hopcell/tower_tools.dart';
import 'package:hopcell/update.dart';
import 'package:hopcell/voice.dart';
import 'package:hopcell/yourbook_link.dart';
import 'package:http/http.dart' as http;
import 'package:http/testing.dart';
import 'package:image/image.dart' as img;
import 'package:latlong2/latlong.dart';
import 'package:package_info_plus/package_info_plus.dart';

final now = DateTime.now();
DateTime ago(int minutes) => now.subtract(Duration(minutes: minutes));
int seconds(DateTime t) => t.millisecondsSinceEpoch ~/ 1000;
Uint8List key(int n) => Uint8List.fromList(List.filled(32, n));
Contact person(int n, String name, {Kind kind = Kind.person, double? lat, double? lon, int heard = 5}) =>
    Contact(key: key(n), name: name, kind: kind, routeLength: 0, lat: lat, lon: lon, heard: seconds(ago(heard)));
Message direct(String text, int minutes, {bool mine = false, Sent state = Sent.delivered, String who = 'Robin'}) =>
    Message(who: mine ? 'Jordan' : who, text: text, at: ago(minutes), stamp: minutes, mine: mine, state: mine ? state : Sent.no, ack: 7);

final mesh = MeshRadio.instance;

/// A repeater that is locked to this radio, as core/src/box.cpp answers.
class PretendBarn {
  bool kept = false, light = false, gateOpen = false, coded = false, signed = true;
  String update = '', loraBoard = '';
  int silent = 0, board = 0, asks = 0;
  String name = 'Barn hill', third = 'off';
  final orders = <String>[];
  final notes = <List<int>>[];
  final may = <String>['${'01' * 32}|Robin'];
  final settings = <String>[]; // what "backup" answers: every setting, as core/src/handset.cpp gives them
  final refuses = <String>{};

  void note(String s, int id, int days, {bool mine = false}) {
    final at = seconds(ago(90)), who = utf8.encode(mine ? 'Jordan' : 'Sam Field');
    notes.add([0xE6, 4, 0, 0, 0, id, ...le32(at), ...le32(at + days * 86400), mine ? 1 : 0, who.length, ...who, ...utf8.encode(s)]);
  }

  List<String> get report => [
    'box|$name|tower|8|locked|owner|78|4|93000', 'recovery|${coded ? 1 : 0}', 'owner|${'63' * 32}|Jordan',
    if (update.isNotEmpty) 'update|9|$update|${signed ? 1 : 0}', if (loraBoard.isNotEmpty) 'lora|$loraBoard',
    'port|1|relay|Yard light|switch|1|high|${light ? 1 : 0}|4|||0|1', 'may|1|${may.join('\nmay|1|')}',
    'port|2|relay|Gate|pulse|2|low|0|5|||0|1', 'port|3|$third|${third == 'off' ? 'Relay 3' : 'Tank'}|switch|1|high|${third == 'sensor' ? 1 : 0}|${third == 'off' ? 0 : 6}|Tank is full|Tank is low|30|0',
    'used|${seconds(ago(200))}|Gate: pressed, by Robin', 'used|${seconds(ago(20))}|Yard light: off, by Jordan',
  ].join('\n').split('\n').where((l) => l != 'may|1|').toList();

  List<String> command(String line) {
    if (line == 'backup') return [for (final l in settings) 'keep|$l', 'keep|end'];
    if (settings.isNotEmpty && !refuses.contains(line)) {
      if (line.contains(' remove ')) settings.remove(settings.where((l) => l.startsWith(line.replaceFirst(' remove ', ' allow '))).firstOrNull);
      if (TowerBackup.allowed(line) || line.startsWith('device ')) {
        final at = settings.indexWhere((l) => TowerBackup.sets(l) == TowerBackup.sets(line));
        if (at >= 0) settings.removeAt(at);
        if (!(line.startsWith('device ') && line.endsWith(' off'))) settings.insert(at < 0 ? settings.length : at, line);
      }
    }
    final set = RegExp(r'^relay 1 (on|off)$').firstMatch(line);
    if (set != null) {
      light = set[1] == 'on';
      return ['Yard light: ${set[1]}.'];
    }
    if (line == 'relay 2 on') return ['Gate: pressed.'];
    if (line.startsWith('relay 3 use ')) third = line.substring(12);
    if (line.startsWith('own name ')) name = line.substring(9);
    if (line.startsWith('relay 1 remove ')) {
      may.clear();
      return ['Removed. Robin can no longer use Yard light.'];
    }
    if (line == 'own code') {
      coded = true;
      return ['code|${'32' * 32}|${'5a' * 20}|$name'];
    }
    return switch (line) {
      'box' => report,
      'history' => [for (var h = 160; h > 0; h--) 'past|${seconds(ago(h * 60))}|3900|${60 + (sin(h / 4) * 20).round()}|${h % 24 < 10 ? 180 : 0}|${h % 24 < 10 ? 400 : 0}|${h % 5}|${-70 - h % 7}'],
      'low' => ['low|30'],
      'low 40' => ['low|40'],
      _ => connected(line).isEmpty ? ['Saved.'] : connected(line),
    };
  }

  List<String> gate(String line) => line == 'box' ? ['box|Lake gate|tower|6|locked||64|2|400000', 'port|1|relay|Lake gate|pulse|1|high|0|4|||0|0'] : ['Lake gate: pressed.'];

  /// What the connected radio and a tower both know.
  List<String> connected(String line) => switch (line) {
    'speed' => ['beside|Water tower', if (asks > 0) 'speed|Water tower|1.8 Mbit/s|1|950 kbit/s|4'],
    'speed test' || 'speed Water tower' => ['Testing. It takes up to 20 seconds.'.substring(asks++ * 0)],
    'quiet scan' => ['Looking. Ask again in 15 seconds. The HaLow link may drop for a moment.'],
    'quiet' => ['quiet|44|8|924000|2|-71', 'quiet|37|1|920500|0|', 'quiet|39|1|921500|1|-90'],
    _ when line.startsWith('code ') => ['K7QF0-2M9XA'],
    _ => const [],
  };
}

PretendBarn barn = PretendBarn();

/// The radio of someone with their own small network, as core/src/joined.cpp answers.
class PretendNet {
  static const mine = '11', lakes = '22', far = '33';
  static String id(String s) => s * 16;
  bool on = false, owner = true, whole = true, together = false;
  String vote = 'can';
  final heard = <String>[];
  final more = <String>[]; // what else it says about its networks
  static final backup = 'backup|winternet-owner-1|${'ab' * 64}|${'cd' * 32}|Pine Road';

  List<String> get report => [
    'net|begin', 'net|me|${id(mine)}|Pine Road|${owner ? 1 : 0}|3|5|${seconds(now)}|${together ? 1 : 0}',
    'net|with|${id(lakes)}|Lakes|1', 'net|with|${id(far)}|Far side|0',
    'net|near|${id('44')}|Mill tower|${seconds(ago(9))}|0|3 networks, 3 towers and 5 people', 'net|near|${id(lakes)}|Lake tower|${seconds(ago(9))}|1|',
    'net|ask|${id('55')}|Valley|in|${seconds(ago(30))}', 'net|wait|K7QF-2M9X|Sam|From the lake',
    'net|tower|${id('a1')}|Barn hill|${id(mine)}|0', 'net|tower|${id('a2')}|Lake tower|${id(lakes)}|0', 'net|tower|${id('a3')}|Old mill|${id(lakes)}|1',
    'net|person|${id('b1')}|Robin|${id(mine)}|AAAA-BBBB', 'net|person|${id('b2')}|Alex|${id(lakes)}|CCCC-DDDD',
    'net|vote|${id('c1')}|1|Remove the tower Dam|Always off|Lakes|${seconds(ago(60))}|${seconds(now) + 3 * 86400 + 3600}|1|0|2|2|0|$vote|${id('a9')}',
    'net|vote|${id('c2')}|4|Move all HaLow links to channel 37|Quieter|Pine Road|${seconds(ago(9000))}|${seconds(ago(60))}|3|0|3|2|1|yes|',
    'net|rules|5|80|50', 'net|limits|10|50|12', 'net|channel|37|${seconds(ago(30))}', ...more, if (whole) 'net|end',
  ];

  List<String> command(String line) {
    if (!on) return const [];
    if (line == 'net') return report;
    if (line == 'owner') return ['owner ${'77' * 32}'];
    if (line == 'network backup') return [backup];
    if (line == 'network banned') return ['banned|${id('d1')}|Max', 'banned|end'];
    if (line == 'id') return ['signing key  ${'e1' * 32}', 'hardware ID  ${'f2' * 6}', 'request code K7QF-2M9X'];
    if (!line.startsWith('net')) return line.startsWith('setup ') ? ['Tower is ready.'] : const [];
    heard.add(line);
    if (line.startsWith('net yes ')) vote = 'yes';
    if (line.startsWith('network tower ')) return ['setup ${'07' * 32} ${'08' * 32} ${'09' * 40}'];
    if (line.startsWith('network new ') || line.startsWith('network restore ')) {
      owner = true;
      return ['network|made|Pine Road'];
    }
    return ['Done.'];
  }
}

PretendNet net = PretendNet();

/// Answers as a radio does: MeshCore's protocol, and HopCell's own part of it.
class PretendRadio extends Pipe {
  late StreamController<Uint8List> _out = StreamController.broadcast(sync: true);
  Completer<void> _ended = Completer();
  final sent = <List<int>>[];
  final _start = <int>[]; // of a line that comes in parts
  bool empty = false, hopcell = true, helps = true;
  bool gone = false; // the connection just broke, and the app doesn't know yet
  bool stuck = false; // takes a line, and never says that it was sent
  int battery = 4000; // millivolts
  int version = 5, share = 0;
  double lat = 51.01, lon = -104;
  static final usualLora = [...le32(910525), ...le32(62500), 7, 5];
  List<int> lora = usualLora;
  String gps = '', vars = 'gps:1,gps_interval:60'; // a HopCell radio's GPS wires, and what a MeshCore radio has
  int wait = 60000; // how long an answer to a text may take
  final texts = <String>[];
  final held = <List<int>>[]; // messages waiting in the radio
  final refused = <int>{}; // commands it doesn't know
  int protocol = 10;
  bool far = true; // whether a repeater answers
  int noise = -120;
  final asked = <String>[]; // commands sent to a repeater, without their tags

  /// The board's own parts, as core/src/parts.cpp answers.
  List<String> parts = const [];
  final roles = <String>[];
  /// Its home WiFi, as core/src/home.cpp answers.
  String wifiName = '', wifiPassword = '';
  bool wifiOn = false;
  List<String> wifi(String line) {
    if (line == 'wifi show') return ['wifi|${wifiOn ? 1 : 0}|${wifiOn ? '192.168.1.7' : ''}|${wifiOn ? 2 : 0}|$wifiName'];
    final m = RegExp(r'^wifi (name|password) "(.*)"$').firstMatch(line);
    if (m?[1] == 'name') wifiName = m![2]!;
    if (m?[1] == 'password') wifiPassword = m![2]!;
    if (line == 'wifi on' && wifiName.isEmpty) return ['First give the name of your WiFi: wifi name <name>'];
    if (line == 'wifi on' || line == 'wifi off') wifiOn = line == 'wifi on';
    return line.startsWith('wifi ') ? ['Saved.'] : const [];
  }

  /// Its neighbours, as core/src/yourbook_link.cpp answers.
  bool neighbourOn = false, neighbourBox = false;
  final neighbours = <String, (int, String)>{};
  List<String> neighbour(String line) {
    if (line == 'yourbook show') return ['yourbook|${neighbourOn ? 1 : 0}|${neighbourBox ? 1 : 0}|${neighbourOn ? '7K2M-4QXD-9F3H-T6WB' : ''}', for (final n in neighbours.entries) 'neighbour|${n.key}|${n.value.$1}|${n.value.$2}'];
    if (line == 'yourbook on' || line == 'yourbook off') neighbourOn = line == 'yourbook on';
    if (line.startsWith('yourbook remove ')) neighbours.remove(line.substring('yourbook remove '.length));
    return line.startsWith('yourbook ') ? ['Saved.'] : const [];
  }

  List<String> role(String line) {
    if (line == 'restart') roles.add(line);
    if (!line.startsWith('role ')) return const [];
    roles.add(line);
    if (parts.isEmpty) return line.endsWith(' check') ? ['This is a radio. Use: role tower, or role radio'] : ['Saved. Restart to use it. Type: restart'];
    return [...parts, if (!line.endsWith(' check')) 'Saved. Restart to use it. Type: restart'];
  }

  /// The signal map of its tower, as core/src/tower.cpp answers.
  final towerMap = <(int, int, bool), Square>{};
  int mapSays = 0, loses = 0; // what it answers, and how many frames get lost
  void _map(List<int> f) {
    if (f[0] == 1) {
      if (mapSays == 0) {
        for (final s in Square.readAll(f.sublist(2))) {
          towerMap[s.key] = towerMap[s.key]?.merge(s) ?? s;
        }
      }
      return say([0xE7, 5, f[1], mapSays]);
    }
    final all = towerMap.values.where((s) => s.part == f[1]).toList(), check = Square.check(all);
    if (mapSays != 0) return say([0xE7, 4, f[1], 0, 0, mapSays]);
    if (hex(f.sublist(2)) == check.toRadixString(16).padLeft(8, '0')) return say([0xE7, 4, f[1], 0xFF, 0xFF, 0]);
    for (var i = 0; i < all.length; i += 12) {
      if (loses > 0) {
        loses--;
      } else {
        say([0xE7, 3, f[1], for (final s in all.skip(i).take(12)) ...s.bytes]);
      }
    }
    say([0xE7, 4, f[1], all.length >> 8, all.length & 255, 0]);
  }

  static const asSet = {
    'get name': '> Ridge', 'get lat': '> 51.08', 'get lon': '> -103.9', 'get advert.loc': '> prefs', 'get owner.info': '> Jo|Call me', 'get radio': '> 910.525,62.5,7,5',
    'get tx': '> 22', 'get radio.rxgain': '> on', 'get dutycycle': '> 50.0%', 'get af': '> 1.0', 'get int.thresh': '> 0', 'get repeat': '> on', 'get flood.max': '> 64', 'get flood.max.unscoped': '> 64',
    'get flood.max.advert': '> 8', 'get loop.detect': '> moderate', 'get path.hash.mode': '> 0', 'get txdelay': '> 0.5', 'get direct.txdelay': '> 0.3', 'get rxdelay': '> 0.0',
    'get advert.interval': '> 0', 'get flood.advert.interval': '> 47', 'get guest.password': '> hello', 'get ro.password': '> ', 'get allow.read.only': '> off', 'get bridge.type': '> none',
    'gps': '> on, active, no fix, continuous', 'gps period': '> 0 (continuous)', 'sensor list': '2 vars\nfan=1\nlimit=40', 'board': 'Some board', 'ver': 'v1.16.0 (Build: 1 Dec 2026)', 'get role': '> repeater',
    'clock': '09:11 - 27/12/2026 UTC', 'powersaving': 'off', 'get public.key': '> 0404', 'region': '*^ F\n lakes F\n  north\n', 'region default': ' default scope is lakes',
  };
  late final Map<String, String> answers = {...asSet};
  String cli(String line) {
    asked.add(line);
    final set = RegExp(r'^set (\S+) (.*)$').firstMatch(line);
    if (set == null) return answers[line] ?? (line.startsWith('get ') ? '??: ${line.substring(4)}' : RegExp(r'^(advert|clock sync|region |setperm |neighbor|discover|password |tempradio |sensor set )').hasMatch(line) ? 'OK' : 'Unknown command');
    if (!answers.containsKey('get ${set[1]}')) return 'unknown config: ${set[1]}';
    if (line == 'set flood.max 63') return 'Error, max 62';
    answers['get ${set[1]}'] = '> ${set[2]}';
    return 'OK';
  }
  String name = 'Jordan';
  final people = [
    person(1, 'Robin', lat: 51.04, lon: -104.02),
    person(2, 'Sam Field', lat: 50.98, lon: -103.92, heard: 50),
    person(3, 'Alex', heard: 3000),
    person(4, 'Ridge', kind: Kind.repeater, lat: 51.08, lon: -103.9),
    person(5, 'Hilltop', kind: Kind.repeater, lat: 51.0, lon: -104.1),
    person(6, 'Notice board', kind: Kind.room, heard: 90),
  ];
  final groups = [
    Channel(0, 'Public', Channel.everyone),
    Channel(1, '#hiking', Channel.secretOf('#hiking')),
    Channel(8, 'Public', Uint8List.fromList(List.filled(16, 0x57))),
    Channel(9, 'Family', Uint8List.fromList(List.filled(16, 3))),
  ];

  void open() {
    _out = StreamController.broadcast(sync: true);
    _ended = Completer();
  }

  @override
  Stream<Uint8List> get frames => _out.stream;
  @override
  Future<void> get ended => _ended.future;
  @override
  Future<void> close() async {
    if (!_ended.isCompleted) _ended.complete();
  }

  void say(List<int> f) => _out.add(Uint8List.fromList(f));
  void text(int code, String s) => say([code, ...utf8.encode(s)]);
  Iterable<List<int>> get own => sent.where((f) => f[0] >= 0xC0);

  @override
  Future<void> send(Uint8List data) async {
    if (_ended.isCompleted || gone) throw const SocketException.closed();
    if (stuck) return Completer<void>().future;
    sent.add(data);
    scheduleMicrotask(() {
      if (refused.contains(data[0])) return say([1, 1]);
      if (data[0] < 0xC0) return _meshcore(data);
      switch (data[0]) {
        case 0xCB:
          _start.addAll(data.sublist(1));
        case 0xC1:
          final line = utf8.decode([..._start, ...data.sublist(1)]);
          _start.clear();
          if (line == 'requests') {
            text(0xD1, 'K7QF-2M9X  key ${'a1' * 32}  tag ${'b2' * 16}  "Sam"  ""');
            text(0xD1, '1 waiting');
          }
          if (line.startsWith('emergency')) text(0xD1, helps ? 'Calling for help. 2 admins. This does not call 911.' : 'You need a network key first.');
          for (final l in [...barn.connected(line), ...net.command(line), ...role(line), ...wifi(line), ...neighbour(line)]) {
            text(0xD1, l);
          }
          if (line == 'join') text(0xD1, 'Asking the nearest tower now. Your code is K7QF-2M9X');
        case 0xC4:
          for (final (m, q, rssi, snr, age, id, name) in [
            (1, 3, -66, 112, 2, 'aabbccddeeff', 'Hilltop'),
            (1, 1, -91, 20, 9, 'aabbccddee01', ''),
            (2, 3, -78, 38, 4, '3f', 'Water tower repeater'),
            (2, 1, -118, -14, 41, '9c', ''),
            (3, 3, -52, 127, 1, 'phone', 'This phone'),
          ]) {
            say([0xDA, m, q, rssi & 255, snr & 255, age, 0, ...utf8.encode(id), 0, ...utf8.encode(name)]);
          }
        case 0xC7:
          _devices();
        case 0xE1:
          say([0xE1, 1 | 2 | (barn.kept ? 4 : 0), 7, 6, 0, 0, 0, ...key(50), ...utf8.encode('Barn hill')]);
          say([0xE1, 2 | 4, 1, 6, 0, 0, 0, ...key(51), ...utf8.encode('Lake gate')]);
        case 0xE2:
          final to = data.sublist(1, 33), line = utf8.decode(data.sublist(33));
          barn.orders.add(line);
          if (barn.silent != 0) return say([0xE3, ...to.sublist(0, 6), barn.silent]);
          final answer = utf8.encode((to[0] == 50 ? barn.command(line) : barn.gate(line)).join('\n'));
          for (var at = 0; at < answer.length; at += 160) {
            final end = min(at + 160, answer.length);
            say([0xE3, ...to.sublist(0, 6), end < answer.length ? 1 : 2, ...answer.sublist(at, end)]);
          }
          return;
        case 0xE4:
          if (data[1] == 50) barn.kept = data[33] == 1;
        case 0xE5:
          return;
        case 0xE6:
          if (data[1] == 1) {
            for (final n in barn.notes) {
              say(n);
            }
          }
          if (data[1] == 2) barn.note(utf8.decode(data.sublist(3)), 9, data[2], mine: true);
          if (data[1] == 3) barn.notes.removeWhere((n) => n[5] == data[5]);
          say([0xE6, 5, barn.board]);
        case 0xE7:
          _map(data.sublist(1));
        case 0xCC || 0xCD || 0xC9:
          _files(data);
          if (data[0] == 0xCD) return;
      }

      say([0xDF, data[0], 1]);
    });
  }

  void _meshcore(Uint8List f) {
    switch (f[0]) {
      case 22:
        say([13, protocol, 50, 16, ...List.filled(16, 0), ...fixedText(hopcell ? 'HopCell radio' : 'Some board', 40), ...fixedText('1', 20), 0, 1]);
      case 1:
        say([5, 1, 20, 22, ...key(99), ...le32(empty ? 0 : (lat * 1e6).round()), ...le32(empty ? 0 : (lon * 1e6).round()), 0, share, 0, 0, ...lora, ...utf8.encode(name)]);
      case 4:
        final all = empty ? <Contact>[] : people;
        say([2, ...le32(all.length)]);
        for (final c in all) {
          say([3, ...c.frame.skip(1)]);
        }
        say([4, 0, 0, 0, 0]);
      case 8:
        name = utf8.decode(f.sublist(1));
        say([0]);
      case 10:
        say(held.isEmpty ? [10] : held.removeAt(0));
      case 20:
        say([12, battery & 255, battery >> 8]);
      case 30:
        final c = people.where((c) => hex(c.key) == hex(f.sublist(1))).firstOrNull;
        say(c == null ? [1, 2] : [3, ...c.frame.skip(1)]);
      case 31:
        final c = empty ? null : groups.where((c) => c.number == f[1]).firstOrNull;
        say([18, f[1], ...(c ?? Channel(f[1], '', Uint8List(16))).frame.skip(2)]);
      case 2 when f[1] == 1:
        say([6, 0, 1, 2, 3, 4, ...le32(1000)]);
        if (!far) return;
        final line = utf8.decode(f.sublist(13)), tagged = RegExp(r'^\d\d\|').hasMatch(line);
        held.add([16, 0, 0, 0, ...f.sublist(7, 13), 0, 1, ...le32(1700000000 + asked.length), ...utf8.encode('${tagged ? line.substring(0, 3) : ''}${cli(tagged ? line.substring(3) : line)}')]);
        say([0x83]);
      case 50:
        say([6, 0, 9, 9, 9, f[33], ...le32(1000)]);
        if (!far) return;
        say([0x8C, 0, 9, 9, 9, f[33], if (f[33] == 6) ...[2, 0, 2, 0, ...key(5).take(6), ...le32(90), 26, ...key(77).take(6), ...le32(7200), 0xF8] else ...[...key(99).take(6), 3, ...key(1).take(6), 2]]);
      case 59:
        say([25, 2, 0]);
      case 55: // who is near: two answers, one to someone else's question, and a damaged one
        say([0]);
        if (!far) return;
        for (final (n, heard, hears, tag) in [(4, 26, -6, f.sublist(3, 7)), (5, 40, 36, f.sublist(3, 7)), (7, 40, 36, [1, 2, 3, 4])]) {
          say([0x8E, heard, 0xA6, 0, 0x92, hears & 255, ...tag, ...key(n)]);
        }
        say([0x8E, 1, 2]);
      case 52: // look for someone through the whole network
        say([6, 1, 1, 2, 3, 4, ...le32(1000)]);
        if (far) say([0x8D, 0, ...f.sublist(2, 8), 2, 5, 4, 1, 4]);
      case 36: // a trace: how well each step heard the one before
        say([6, 0, ...f.sublist(1, 5), ...le32(1000)]);
        final way = f.sublist(10);
        say([0x89, 0, 1, 0, 9, 9, 9, 9, 0, 0, 0, 0, 4, 40, 40]); // someone else's
        if (far) say([0x89, 0, way.length, 0, ...f.sublist(1, 9), ...way, for (var i = 0; i <= way.length; i++) (30 - 14 * i) & 255]);
      case 11:
        lora = f.sublist(1, 11);
        say([0]);
      case 57: // the regions of a repeater, after someone else's answer
        say([6, 0, 7, 7, 7, 7, ...le32(1000)]);
        say([0x8C, 0, 1, 2, 3, 4, 0, 0, 0, 0, ...utf8.encode('wrong')]);
        if (far) say([0x8C, 0, 7, 7, 7, 7, 0, 0, 0, 0, ...utf8.encode('*,lakes,north')]);
      case 43:
        say([23, ...le32(0), ...le32(1000)]);
      case 14:
        final p = FrameReader(f);
        lat = p.i32() / 1e6;
        lon = p.i32() / 1e6;
        say([0]);
      case 38:
        share = f[3];
        say([0]);
      case 40:
        say([21, ...utf8.encode(vars)]);
      case 64:
        say([28]);
      case 56:
        say([24, f[1], ...switch (f[1]) { 0 => [0xA0, 0x0F, ...le32(90000), 0, 0, 0], 1 => [noise & 255, noise >> 8 & 255, 0xA6, 40, ...le32(4000), ...le32(9000)], _ => [...le32(1200), ...le32(800)] }]);
      case 66:
        final said = cli(utf8.decode(f.sublist(1)));
        say([29, ...utf8.encode(said)]);
      case 2:
        texts.add(utf8.decode(f.sublist(13)));
        say([6, 0, 1, 2, 3, 4, ...le32(wait)]);
      case 3:
        texts.add(utf8.decode(f.sublist(7)));
        say([0]);
      case 26:
        say([6, 0, 0, 0, 0, 0, ...le32(1000)]);
        say(f.length > 40 ? [0x86, 0, ...f.sublist(1, 7)] : [0x85, 1, ...f.sublist(1, 7)]);
      case 27:
        say([6, 0, 0, 0, 0, 0, ...le32(1000)]);
        say([0x87, 0, ...f.sublist(1, 7), 0xA0, 0x0F, 2, 0, 0x90, 0xFF, 0xA6, 0xFF, ...le32(1200), ...le32(800), ...le32(400), ...le32(90000)]);
      default:
        say([0]);
    }
  }

  // A file going to the radio, and one waiting there for the phone.
  bool takesFiles = true;
  List<int> _token = [];
  int _size = 0;
  final uploaded = <int>[];
  Uint8List waiting = Uint8List(0);
  int skip = 0; // parts to lose
  void offer(int id, String name) => say([0xDD, ...List.filled(8, id), ...key(1), 255, 0, 0, 0, 0x60, waiting.length & 255, waiting.length >> 8 & 255, waiting.length >> 16, 0, ...utf8.encode(name)]);

  void _files(Uint8List f) {
    if (f[0] == 0xCC) {
      _token = f.sublist(1, 9);
      _size = f[42] | f[43] << 8 | f[44] << 16;
      uploaded.clear();
    } else if (f[0] == 0xCD) {
      uploaded.addAll(f.sublist(5));
      if (uploaded.length == _size) say([0xD7, ..._token, ...List.filled(8, takesFiles ? 0x77 : 0)]);
    } else if (f.length == 14) {
      var at = f[9] | f[10] << 8 | f[11] << 16;
      for (var i = 0; i < f[13] && at < waiting.length; i++, at += 150) {
        if (skip > 0 && --skip == 0) continue;
        say([0xDE, ...f.sublist(1, 9), at & 255, at >> 8 & 255, at >> 16, 0, ...waiting.sublist(at, at + 150 > waiting.length ? waiting.length : at + 150)]);
      }
    }
  }

  void _devices() {
    for (final d in [
      'led|Light (LED)|pin||led 47',
      'beeper|Beeper|pin||beeper 48',
      'emergency|Emergency button|pin||emergency 21',
      'talk|Talk button|pin||',
      'switch|Rotary switch|position 1,position 2,position 3,position 4||switch 38 39 40 41',
      'gps|GPS|receive,send|speed|$gps',
      'battery|Battery voltage (lithium-ion)|pin|divider|battery 1 200',
      'lora|LoRa radio (MeshCore KISS modem)|receive,send||lora 17 18',
      'bme280|Temperature, humidity and pressure (BME280)|data,clock||bme280 8 9',
    ]) {
      say([0xD8, 0, ...utf8.encode(d)]);
    }
    say([0xD8, 0xFF, ...utf8.encode('1,2,7,8,9,15,16,17,18,21,38,39,40,41,42,47,48')]);
    for (final (n, type, to, words) in [(1, 1, 'Public', 'I made it to camp'), (2, 1, 'Public', 'Running late'), (3, 2, 'Family', 'Please come and get me'), (4, 4, 'Public', 'Testing over LoRa')]) {
      say([0xD8, n, type, ...utf8.encode(to), 0, ...utf8.encode(words)]);
    }
    for (var n = 5; n <= 16; n++) {
      say([0xD8, n, 0, 0]); // a real radio tells about its empty places too
    }
  }

  void status({required bool tower, bool connected = true}) {
    say([0xD0, 1, (connected ? 1 : 0) | 2 | 4 | 8 | 16 | 64, tower ? 0xFF : 5, 87, ...le32(version), 0xA0, 0x0F, 0, ...utf8.encode('Hilltop'), 0, ...utf8.encode('4 C, 61% humidity')]);
  }
}


/// In place of the phone's own radio program, which only Android's build has.
class _Program implements HomeProgram {
  final given = <(int, List<int>)>[];
  final out = <(int, Uint8List)>[];
  int now = 0;
  bool good = true;
  @override
  bool give(int what, [Uint8List? data]) {
    given.add((what, [...?data]));
    if (what == HomeProgram.opened) out.add((HomeProgram.radio, Uint8List.fromList([1, 1])));
    return what != HomeProgram.radio || good;
  }

  @override
  void tick() {}
  @override
  (int, Uint8List)? take() => out.isEmpty ? null : out.removeAt(0);
  @override
  int get state => now;
}

final radio = PretendRadio();
final link = HopCellLink.instance;

/// Connects the app to the pretend radio, in this test's own clock.
Future<void> connect([WidgetTester? t]) async {
  await mesh.disconnect();
  radio.open();
  link.listen();
  Boxes.instance.start();
  await mesh.start(radio, const LastRadio('network', 'pretend:5000', 'HopCell Jordan'));
  // More than once: some steps wait for something outside the test's own clock.
  for (var i = 0; t != null && i < 6; i++) {
    await t.runAsync(() => Future<void>.delayed(Duration.zero));
    await t.pump(const Duration(seconds: 1));
  }
}

/// Every test ends without a radio, and without clocks that still run.
Future<void> leave(WidgetTester t) async {
  await t.pumpWidget(const SizedBox());
  await mesh.disconnect();
  if (SosFollow.instance.isOn) SosFollow.instance.forget();
  await t.pump(const Duration(seconds: 100));
}

/// The app on one of its tabs.
Widget shell(int tab) {
  tabNow.value = tab;
  return const HopShell();
}

Widget app(Widget home, {bool dark = false, double text = 1}) => MaterialApp(
  debugShowCheckedModeBanner: false,
  theme: hopTheme(dark ? Look.night : Look.day),
  localizationsDelegates: GlobalMaterialLocalizations.delegates,
  supportedLocales: const [Locale('en', 'CA')],
  navigatorKey: pages,
  builder: (c, w) => MediaQuery(data: MediaQuery.of(c).copyWith(textScaler: TextScaler.linear(text)), child: WithTabs(w!)),
  home: home,
);

void main() {
  final folder = Directory.systemTemp.createTempSync('hopcell');

  setUpAll(() async {
    TestWidgetsFlutterBinding.ensureInitialized();
    PackageInfo.setMockInitialValues(appName: 'HopCell', packageName: 'io.github.bclml.hopcell', version: '1.0.0', buildNumber: '1', buildSignature: '');
    final m = TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    m.setMockMethodCallHandler(const MethodChannel('plugins.flutter.io/path_provider'), (_) async => folder.path);
    m.setMockMethodCallHandler(const MethodChannel('com.llfbandit.record/messages'), (_) async => null);
    m.setMockMethodCallHandler(const MethodChannel('hopcell/notices'), (c) async => c.method == 'allowed' || c.method == 'allow' ? true : null);
    for (final (family, file) in [('Barlow', 'Barlow'), ('Barlow Semi Condensed', 'BarlowSemiCondensed')]) {
      final f = FontLoader(family);
      for (final w in ['Regular', 'Medium', 'SemiBold', 'Bold']) {
        f.addFont(Future.value(ByteData.sublistView(File('fonts/$file-$w.ttf').readAsBytesSync())));
      }
      await f.load();
    }
    final icons = File('${Platform.environment['FLUTTER_ROOT']}/bin/cache/artifacts/material_fonts/MaterialIcons-Regular.otf');
    if (icons.existsSync()) await (FontLoader('MaterialIcons')..addFont(Future.value(ByteData.sublistView(icons.readAsBytesSync())))).load();
    addFontLicence();
  });

  void meter(int registration, bool key, int method, int bars, int rssi) => radio.say([0xDB, registration, key ? 1 : 0, method, bars, rssi & 255]);

  /// [ready]: what the radio says before the screen opens. Null: no radio.
  Future<void> open(WidgetTester tester, Widget screen, String picture, {void Function()? ready, Future<void> Function()? then, bool dark = false, bool on = true, Size size = const Size(1080, 2160), double text = 1}) async {
    tester.view.physicalSize = size;
    tester.view.devicePixelRatio = 2.6;
    addTearDown(tester.view.reset);
    if (on) {
      await connect(tester);
      radio.status(tower: false);
      meter(0, true, 1, 4, -71);
      ready?.call();
    }
    await tester.pumpWidget(app(screen, dark: dark, text: text));
    await tester.pump(const Duration(seconds: 1));
    await tester.pump(const Duration(seconds: 1));
    if (then != null) await then();
    expect(tester.takeException(), isNull);
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/$picture.png'));
    // Scroll to the end, to build everything.
    final list = find.byType(Scrollable);
    if (list.evaluate().isNotEmpty) await tester.drag(list.first, const Offset(0, -3000), warnIfMissed: false);
    await tester.pump(const Duration(seconds: 1));
    expect(tester.takeException(), isNull);
    await leave(tester);
  }

  group('home radio', () {
    tearDown(() {
      radio
        ..version = 5
        ..wifiOn = false
        ..wifiName = ''
        ..wifiPassword = '';
    });
    testWidgets('found on the WiFi, next to the other ways', (t) => open(t, FindRadioScreen(power: Stream.value(true), look: () => const Stream.empty(), homes: () => Stream.fromIterable(const [FoundHome('192.168.1.7:5001', 'Jordan')])), 'home-connect', on: false, then: () async {
      expect(find.text('USB cable'), findsOneWidget);
      expect(find.text('Network'), findsOneWidget);
      expect(find.text('Looking for radios nearby...'), findsOneWidget); // over Bluetooth, as before
      await t.tap(find.text('Home Wi-Fi'));
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('Jordan'), findsOneWidget);
      expect(find.text('Type its address'), findsOneWidget);
    }));
    testWidgets('its owner turns it on', (t) => open(t, const HomeRadioScreen(), 'home-radio', ready: () {
      radio.version = homeFirmware;
      radio.status(tower: false);
    }, then: () async {
      Future<void> wait() async {
        for (var i = 0; i < 4; i++) {
          await t.pump(const Duration(seconds: 1));
        }
      }

      await wait();
      expect(find.text('Off'), findsOneWidget);
      await t.enterText(find.byType(TextField).first, 'Pine Road ');
      await t.enterText(find.byType(TextField).last, 'correct horse');
      await t.tap(find.text('Turn on'));
      await wait();
      expect((radio.wifiOn, radio.wifiName, radio.wifiPassword), (true, 'Pine Road ', 'correct horse'));
      expect(find.text('On your Wi-Fi, at 192.168.1.7'), findsOneWidget);
      expect(find.text('2 people connected now'), findsOneWidget);
      expect(find.text('correct horse'), findsNothing);
      expect([...link.lines, ...link.events].join(), isNot(contains('horse')));
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/home-radio-on.png'));
      await t.pump(const Duration(seconds: 5));
      await t.tap(find.text('Turn off'));
      await wait();
      expect(radio.wifiOn, isFalse);
      expect(radio.wifiName, 'Pine Road '); // kept for the next time
    }));
    testWidgets('YourBook link', (t) => open(t, const YourBookLinkScreen(), 'yourbook-link', ready: () {
      radio
        ..version = neighbourFirmware
        ..neighbourOn = false
        ..neighbourBox = false
        ..neighbours.clear();
      radio.status(tower: false);
    }, then: () async {
      Future<void> wait() async {
        for (var i = 0; i < 6; i++) {
          await t.pump(const Duration(seconds: 1));
        }
      }

      await wait();
      expect(find.text('Scan the picture'), findsOneWidget);
      await t.tap(find.text('Get a code to type instead'));
      await wait();
      expect(radio.neighbourOn, isTrue);
      expect(find.textContaining('7K2M-4QXD-9F3H-T6WB'), findsOneWidget);
      // What a box shows, and what it never does.
      expect(boxCode('hopcell://box/7K2M4QXD9F3HT6WB'), '7K2M4QXD9F3HT6WB');
      for (final x in ['7K2M4QXD9F3HT6WB', 'hopcell://box/7K2M', 'hopcell://box/7K2M4QXD9F3HT6WU', 'https://box/7K2M4QXD9F3HT6WB', 'hopcell://box/7K2M4QXD9F3HT6WB/x']) {
        expect(boxCode(x), isNull);
      }
      // Whoever has the code can use the radio, so it is in no list and no report.
      expect([...link.lines, ...link.events].join(), isNot(contains('7K2M')));
      radio
        ..neighbourBox = true
        ..neighbours['aa'] = (1, 'Robin | Jo')
        ..neighbours['bb'] = (2, 'Sam Field');
      await wait();
      expect(find.text('Your box is connected'), findsOneWidget);
      expect(find.textContaining('7K2M'), findsNothing);
      expect(find.text('Robin | Jo'), findsOneWidget);
      expect(find.text('Connected'), findsOneWidget);
      expect(find.textContaining('Its owner can turn it on'), findsOneWidget);
      await t.tap(find.byTooltip('Remove Sam Field'));
      await wait();
      await t.tap(find.text('Remove'));
      await wait();
      expect(radio.neighbours.keys, ['aa']);
    }));
    testWidgets('older firmware is told about', (t) => open(t, const HomeRadioScreen(), 'home-radio-old', ready: () => radio.status(tower: false), then: () async => expect(find.textContaining('needs firmware'), findsOneWidget)));
    testWidgets('settings of somebody who shares one', (t) => open(t, shell(4), 'home-settings', ready: () => mesh.last = const LastRadio('home', '192.168.1.7:5001', 'Jordan'), then: () async {
      expect(find.text('Through the home radio of Jordan'), findsOneWidget);
      for (final x in ['Pins and sensors', 'Home Wi-Fi', 'All radio settings', 'Ready-made messages']) {
        expect(find.text(x, skipOffstage: false), findsNothing);
      }
    }));

    test('the bytes go through the phone\'s own program', () async {
      final server = await ServerSocket.bind(InternetAddress.loopbackIPv4, 0), got = <int>[];
      Socket? other;
      server.listen((s) {
        other = s;
        unawaited(s.done.then((_) {}, onError: (Object _) {})); // the phone hangs up
        s.listen(got.addAll, onError: (Object _) {});
      });
      Future<HomePipe> to(_Program p) async => HomePipe(await Socket.connect(InternetAddress.loopbackIPv4, server.port), p);
      Future<void> moment() => Future<void>.delayed(const Duration(milliseconds: 100));
      final p = _Program(), pipe = await to(p), frames = <List<int>>[];
      pipe.frames.listen(frames.add);
      await moment();
      expect(p.given.first.$1, HomeProgram.opened);
      expect(got, [1, 1]); // its hello
      p.now = 1;
      other!.add([7, 7, 7]);
      await pipe.welcomed();
      expect((p.given.last.$1, hex(p.given.last.$2)), (HomeProgram.radio, '070707'));
      p.out.add((HomeProgram.app, Uint8List.fromList([5, 6])));
      await pipe.send(Uint8List.fromList([22, 3]));
      expect((p.given.last.$1, hex(p.given.last.$2)), (HomeProgram.app, '1603'));
      expect(frames.last, [5, 6]);
      // A newer connection takes over: the older one ends, and doesn't close the newer one.
      final second = await to(p);
      await pipe.ended;
      expect([for (final (w, _) in p.given.skip(p.given.length - 2)) w], [HomeProgram.closed, HomeProgram.opened]);
      await pipe.close();
      expect(p.given.last.$1, HomeProgram.opened);
      // It has no room.
      p.now = 2;
      await moment();
      other!.add([9]);
      await expectLater(second.welcomed(), throwsA(isA<PhoneRefused>().having((e) => e.code, 'code', 'homeFull')));
      // Not a home radio at all.
      p
        ..now = 0
        ..good = false;
      final third = await to(p);
      await moment();
      other!.add([1, 2, 3]);
      await expectLater(third.welcomed(), throwsA(isA<PhoneRefused>().having((e) => e.code, 'code', 'homeGone')));
      await server.close();
    });
    test('a home radio is found by asking', () async {
      final s = await RawDatagramSocket.bind(InternetAddress.loopbackIPv4, 0);
      s.listen((e) {
        final d = e == RawSocketEvent.read ? s.receive() : null;
        if (d != null && utf8.decode(d.data) == 'HopCell home?') s.send(utf8.encode('HopCell home|Jordan'), d.address, d.port);
      });
      final all = await findHomes(wait: const Duration(milliseconds: 1500), port: s.port, also: ['127.0.0.1']).toList();
      expect(all.map((h) => (h.address, h.name)), [('127.0.0.1:${s.port}', 'Jordan')]);
      s.close();
    });
  });

  for (final tower in [false, true]) {
    final kind = tower ? 'tower' : 'radio';
    void ready() => radio.status(tower: tower);
    testWidgets('$kind access', (t) => open(t, const AccessScreen(), '$kind-access', ready: ready));
    testWidgets('$kind pins', (t) => open(t, const DevicesScreen(), '$kind-pins', ready: ready));
    testWidgets('$kind updates', (t) => open(t, const UpdatesScreen(), '$kind-updates', ready: ready));
    testWidgets('$kind settings', (t) => open(t, shell(4), '$kind-settings', ready: ready));
  }
  testWidgets('placement test', (t) => open(t, const PlacementScreen(), 'placement', ready: () => radio.status(tower: true), then: () async => expect(link.heard.length, 5)));
  testWidgets('requests', (t) => open(t, const RequestsScreen(), 'requests', then: () async => expect(find.text('Code K7QF-2M9X'), findsOneWidget)));

  void talked() {
    mesh.saved.conversations.clear();
    mesh.saved.of(hex(key(1)))
      ..unread = 1
      ..messages.addAll([
        direct('Are you up at the lake yet?', 42),
        direct('Just got here. Water is calm, no wind.', 40, mine: true),
        direct('Nice. We leave in ten minutes, and it is about an hour from the junction if the road is dry.', 38),
        direct('Map: https://example.com/lake.', 37),
        direct('See you at the launch', 3, mine: true, state: Sent.sent),
        direct('Bring the blue rope', 2, mine: true, state: Sent.failed),
      ]);
    mesh.saved.of(radio.groups[3].id)
      ..unread = 2
      ..messages.addAll([direct('Supper is at six', 70, who: 'Sam Field'), direct('@[Sam Field] We will be there', 66), direct('Me too', 65, mine: true)]);
    mesh.saved.of(radio.groups[2].id).messages.add(direct('Road is open past the bridge', 12, who: 'Alex'));
    link.recordings
      ..clear()
      ..add(Recording(id: '01', idBytes: Uint8List(8), from: key(1), place: 255, seconds: 8, emergency: false, mine: false, sent: ago(4), sound: Uint8List(3), have: 3))
      ..add(Recording(id: '02', idBytes: Uint8List(8), from: key(2), place: 9, seconds: 14, emergency: false, mine: false, sent: ago(6), sound: Uint8List(3), have: 3, state: 3));
    link.files
      ..clear()
      ..add(SmallFile(id: 'f1', idBytes: Uint8List(8), from: key(1), place: 255, name: 'Trail map.pdf', mine: false, sent: ago(36), content: Uint8List(83000), have: 83000, seen: true))
      ..add(SmallFile(id: 'f2', idBytes: Uint8List(8), from: key(2), place: 9, name: 'Route.gpx', mine: false, sent: ago(7), content: Uint8List(21000), have: 21000, seen: true));
  }

  void forget() {
    mesh.saved.conversations.clear();
    link.recordings.clear();
    link.files.clear();
  }

  // Every tab and conversation: day, night, and on a small phone with large letters.
  for (final (kind, dark, size, text) in [('', false, const Size(1080, 2160), 1.0), ('-dark', true, const Size(1080, 2160), 1.0), ('-large', false, const Size(840, 1500), 1.6)]) {
    group('design$kind', () {
      tearDown(forget);
      Future<void> show(WidgetTester t, Widget w, String name, {bool on = true, Future<void> Function()? then}) {
        talked();
        return open(t, w, '$name$kind', dark: dark, size: size, text: text, on: on, ready: () => radio.say([0xD9, ...key(1), 1, 1]), then: then);
      }

      testWidgets('connect', (t) => show(t, FindRadioScreen(power: Stream.value(true), look: () => Stream.fromIterable([FoundRadio('AA:01', 'HopCell Jordan', -58), FoundRadio('AA:02', 'HopCell Hilltop', -79), FoundRadio('AA:03', 'MeshCore-3F9A', -88)])), 'connect', on: false, then: () async => expect(find.text('HopCell Hilltop'), findsOneWidget)));
      testWidgets('contacts', (t) => show(t, shell(0), 'contacts', then: () async {
        expect(find.text('Robin'), findsOneWidget);
        expect(find.text('Family'), findsNothing);
      }));
      testWidgets('channels', (t) => show(t, shell(1), 'channels', then: () async {
        expect(find.text('Family'), findsOneWidget);
        expect(find.text('MeshCore Public'), findsOneWidget);
        expect(find.text('Robin'), findsNothing);
      }));
      testWidgets('talk', (t) => show(t, ConversationScreen(group: radio.groups[2]), 'talk'));
      testWidgets('map', (t) => show(t, const Scaffold(body: MapTab(ground: SizedBox.expand())), 'map'));
      testWidgets('settings', (t) => show(t, shell(4), 'settings', then: () async => expect(find.text('Settings'), findsNWidgets(2))));
      testWidgets('tools', (t) => show(t, shell(3), 'tools', then: () async => expect(find.text('Packet log'), findsOneWidget)));
      testWidgets('conversation', (t) => show(t, ConversationScreen(person: radio.people.first), 'conversation'));
      testWidgets('channel', (t) => show(t, ConversationScreen(group: radio.groups[3]), 'channel', then: () async {
        if (kind == '-large') await t.drag(find.byType(ListView).first, const Offset(0, 300)); // large letters leave room for fewer
        await t.pump();
        expect(find.text('@Sam Field We will be there'), findsOneWidget);
      }));
      testWidgets('repeater', (t) => show(t, RemoteScreen(radio.people[3]), 'repeater', then: () async {
        await t.tap(find.text('Status'));
        await t.pump(const Duration(seconds: 1));
        expect(find.text('Battery'), findsOneWidget);
      }));
      testWidgets('LoRa settings', (t) => show(t, Builder(builder: (_) => mesh.self == null ? const SizedBox() : const LoraScreen()), 'lora'));
      testWidgets('position', (t) => show(t, const PlaceScreen(), 'position'));
      testWidgets('QR code', (t) => show(t, CardScreen(title: 'Robin', link: radio.people.first.link, about: 'Scan it.'), 'qr'));
    });
  }

  testWidgets('five separate tabs, and no Talk tab', (t) async {
    talked();
    await connect(t);
    radio.status(tower: false);
    await t.pumpWidget(app(shell(0)));
    await t.pump(const Duration(seconds: 1));
    for (final (name, row) in [('Channels', 'Family'), ('Contacts', 'Robin'), ('Tools', 'Packet log'), ('Settings', 'Test a tower spot')]) {
      await t.tap(find.descendant(of: find.byType(HopNav), matching: find.text(name)));
      await t.pump(const Duration(seconds: 1));
      expect(find.text(row).hitTestable(), findsOneWidget);
    }
    double left(String name) => t.getCenter(find.descendant(of: find.byType(HopNav), matching: find.text(name))).dx;
    final tabs = [for (final name in ['Contacts', 'Channels', 'Map', 'Tools', 'Settings']) left(name)];
    expect(tabs, [...tabs]..sort()); // Tools just before Settings
    expect(find.text('Talk'), findsNothing);
    await leave(t);
    forget();
  });
  testWidgets('the app itself starts', (t) async {
    await t.pumpWidget(const HopCellApp());
    await t.pump(const Duration(seconds: 1));
    expect(find.byType(HopNav), findsOneWidget);
    expect(t.takeException(), isNull);
    await leave(t);
  });
  testWidgets('no radio, nothing saved', (t) async {
    forget();
    radio.empty = true;
    await connect(t);
    await mesh.disconnect();
    for (var i = 0; i < 5; i++) {
      await open(t, i == 2 ? const Scaffold(body: MapTab(ground: SizedBox.expand())) : shell(i), 'empty-$i', on: false, then: null);
    }
    radio.empty = false;
  });
  testWidgets('HaLow and LoRa are told apart', (t) async {
    await connect(t);
    radio.status(tower: false);
    expect(RadioLink.all().map((x) => x.ok), [true, true]);
    radio.status(tower: false, connected: false);
    expect(RadioLink.all().map((x) => x.ok), [false, true]);
    expect(RadioLink.all().first.words, 'no tower in range');
    link.isHopCell = false;
    expect(RadioLink.all().map((x) => x.ok), [false, true]);
    expect(RadioLink.all().first.words, 'this radio has none');
    await leave(t);
  });

  group('contacts, channels and messages', () {
    setUp(() {
      forget();
      radio.texts.clear();
      radio.sent.clear();
      radio.held.clear();
      radio.wait = 60000;
    });
    tearDown(() {
      radio.hopcell = true;
      radio.refused.clear();
      forget();
    });
    String state(Contact c) => mesh.saved.of(c.id).messages.last.state.name;

    testWidgets('a radio\'s contacts and channels are read', (t) async {
      await connect(t);
      expect(mesh.contacts.map((c) => c.name), ['Robin', 'Sam Field', 'Alex', 'Ridge', 'Hilltop', 'Notice board']);
      expect(mesh.channels.map((c) => c.number), [0, 1, 8, 9]);
      expect(mesh.channels[1].isHashtag, isTrue);
      expect(mesh.myName, 'Jordan');
      expect(mesh.millivolts, 4000);
      expect(mesh.loading, isFalse);
      expect(link.isHopCell, isTrue);
      await leave(t);
    });
    testWidgets('a MeshCore radio works too, and is not taken for a HopCell one', (t) async {
      radio.hopcell = false;
      await connect(t);
      expect(link.isHopCell, isFalse);
      expect(radio.own, isEmpty);
      expect(mesh.contacts.length, 6);
      await t.pumpWidget(app(shell(1)));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('#hiking'), findsOneWidget);
      await leave(t);
    });
    testWidgets('a message is written, counted and sent', (t) async {
      await connect(t);
      await t.pumpWidget(app(ConversationScreen(person: radio.people.first)));
      await t.pump(const Duration(seconds: 1));
      await t.enterText(find.byType(TextField), 'é' * 67);
      await t.pump();
      expect(find.text('-1'), findsOneWidget);
      await t.tap(find.byTooltip('Send'));
      expect(radio.texts, isEmpty);
      await t.enterText(find.byType(TextField), 'On my way');
      await t.pump();
      await t.tap(find.byTooltip('Send'));
      await t.pump(const Duration(seconds: 1));
      expect(radio.texts, ['On my way']);
      expect(find.textContaining('Sent, not delivered yet'), findsOneWidget);
      radio.say([0x82, 1, 2, 3, 4, 0, 0, 0, 0]);
      await t.pump(const Duration(seconds: 1));
      expect(find.textContaining('Delivered'), findsOneWidget);
      await leave(t);
    });
    testWidgets('over LoRa it is tried three times, then called not delivered', (t) async {
      await connect(t);
      radio.wait = 2000;
      radio.sent.clear();
      await mesh.write(mesh.contacts.first, 'Hello');
      expect(state(mesh.contacts.first), 'sent');
      await t.pump(const Duration(seconds: 5));
      await t.pump(const Duration(seconds: 5));
      await t.pump(const Duration(seconds: 5));
      expect(radio.texts, ['Hello', 'Hello', 'Hello']);
      final tries = radio.sent.where((f) => f[0] == 2).toList();
      expect(tries.map((f) => f[2]), [0, 1, 2]);
      expect(tries.map((f) => hex(f.sublist(3, 7))).toSet().length, 1); // the same time, so the other radio knows it is the same text
      expect(radio.sent.where((f) => f[0] == 13).length, 1);
      expect(state(mesh.contacts.first), 'failed');
      radio.say([0x82, 1, 2, 3, 4, 0, 0, 0, 0]); // it arrived after all
      expect(state(mesh.contacts.first), 'delivered');
      await leave(t);
    });
    testWidgets('one the radio refuses is marked, and can be sent again', (t) async {
      await connect(t);
      radio.refused.add(2);
      await t.pumpWidget(app(ConversationScreen(person: radio.people.first)));
      await t.pump(const Duration(seconds: 1));
      await t.enterText(find.byType(TextField), 'Hello');
      await t.pump();
      await t.tap(find.byTooltip('Send'));
      await t.pump(const Duration(seconds: 1));
      expect(find.textContaining('Tap to send again'), findsOneWidget);
      radio.refused.clear();
      await t.pump(const Duration(seconds: 5));
      await t.tap(find.text('Hello'));
      await t.pump(const Duration(seconds: 1));
      expect(radio.texts, ['Hello']);
      expect(mesh.saved.of(radio.people.first.id).messages.length, 1);
      await leave(t);
    });
    testWidgets('waiting messages are fetched, sorted and counted once', (t) async {
      final told = <String>[];
      mesh.onMessage = (id, who, text) => told.add('$who: $text');
      final at = le32(seconds(ago(30)));
      radio.held.addAll([
        [16, 0, 0, 0, ...key(1).sublist(0, 6), 0, 0, ...at, ...utf8.encode('Hi')],
        [16, 0, 0, 0, ...key(1).sublist(0, 6), 0, 0, ...at, ...utf8.encode('Hi')], // the same one again
        [17, 0, 0, 0, 9, 0, 0, ...at, ...utf8.encode('Sam Field: Supper: at six')],
        [16, 0, 0, 0, ...key(6).sublist(0, 6), 0, 2, ...at, ...key(2).sublist(0, 4), ...utf8.encode('Trail closed')],
        [16, 0], // damaged
      ]);
      await connect(t);
      expect(told, ['Robin: Hi', 'Sam Field: Supper: at six', 'Sam Field: Trail closed']);
      expect(mesh.unread(hex(key(1))), 1);
      mesh.open = hex(key(1));
      expect(mesh.unread(hex(key(1))), 0);
      radio.held.add([16, 0, 0, 0, ...key(1).sublist(0, 6), 0, 0, ...le32(seconds(now)), ...utf8.encode('Still there?')]);
      radio.say([0x83]);
      await t.pump(const Duration(seconds: 1));
      expect(mesh.saved.of(hex(key(1))).messages.length, 2);
      expect(mesh.unread(hex(key(1))), 0); // it is on screen
      expect(told.length, 3);
      mesh.open = null;
      mesh.onMessage = null;
      await leave(t);
    });
    testWidgets('a message that comes before the channels are read is not lost', (t) async {
      final told = <String>[], here = radio.groups[3];
      mesh.onMessage = (_, who, text) => told.add('$who: $text');
      addTearDown(() => mesh.onMessage = null);
      await mesh.disconnect();
      mesh.channels = []; // a radio that this phone never saw
      radio.open();
      link.listen();
      radio.held.add([17, 0, 0, 0, here.number, 0, 0, ...le32(seconds(now)), ...utf8.encode('Sam Field: Early')]);
      await mesh.start(radio, const LastRadio('network', 'pretend:5000', 'HopCell Jordan'));
      radio.say([0x83]);
      await t.pump(const Duration(seconds: 6));
      expect(told, ['Sam Field: Early']);
      await leave(t);
    });
    testWidgets('hops are under every message that came in', (t) async {
      await connect(t);
      t.view.physicalSize = const Size(1080, 2400);
      t.view.devicePixelRatio = 2.6;
      addTearDown(t.view.reset);
      final group = radio.groups[3];
      for (final (i, path) in [0, 1, 0x43, 0xFF].indexed) { // 0x43: 3 hops, with two bytes for each
        radio.held.add([17, 0, 0, 0, group.number, path, 0, ...le32(seconds(ago(9 - i))), ...utf8.encode('Sam Field: Number $i')]);
      }
      radio.say([0x83]);
      await t.pump(const Duration(seconds: 1));
      final here = mesh.saved.of(group.id).messages.where((m) => m.text.startsWith('Number')).toList();
      expect([for (final m in here) m.hops], ['0 hops', '1 hop', '3 hops', 'Hops not known']);
      expect(Message.load(jsonDecode(jsonEncode(here.last.saved)) as Map<String, dynamic>).hops, 'Hops not known');
      await t.pumpWidget(app(ConversationScreen(group: group)));
      await t.pump(const Duration(seconds: 1));
      for (final x in ['0 hops', '1 hop', '3 hops']) {
        expect(find.text(x), findsOneWidget);
      }
      expect(find.textContaining('Hops not known, '), findsOneWidget); // the last one also has its time
      await leave(t);
    });
    testWidgets('a reply names who it is for', (t) async {
      talked();
      await connect(t);
      t.view.physicalSize = const Size(1080, 2400);
      t.view.devicePixelRatio = 2.6;
      addTearDown(t.view.reset);
      await t.pumpWidget(app(ConversationScreen(group: radio.groups[3])));
      await t.pump(const Duration(seconds: 1));
      await t.longPress(find.text('Supper is at six'));
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      await t.tap(find.text('Reply to Sam Field'));
      await t.pump(const Duration(seconds: 1));
      await t.enterText(find.byType(TextField), 'Good');
      await t.pump();
      await t.tap(find.byTooltip('Send'));
      await t.pump(const Duration(seconds: 1));
      expect(radio.texts, ['@[Sam Field] Good']);
      await leave(t);
    });
    testWidgets('contacts can be added, named a favourite and deleted', (t) async {
      await connect(t);
      radio.say([0x8A, ...person(20, 'Kim').frame.skip(1)]);
      await t.pump(const Duration(seconds: 1));
      expect(mesh.heard.values.single.name, 'Kim');
      await mesh.put(mesh.heard.values.single);
      expect(mesh.heard, isEmpty);
      await mesh.favourite(mesh.contact(hex(key(20)))!, true);
      expect(mesh.contact(hex(key(20)))!.favourite, isTrue);
      expect(radio.sent.where((f) => f[0] == 9).length, 2);
      await t.pumpWidget(app(shell(0)));
      await t.pump(const Duration(seconds: 1));
      await t.longPress(find.text('Kim'));
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      for (final s in ['Not a favourite any more', 'Share', 'Delete']) {
        expect(find.text(s), findsOneWidget);
      }
      await t.tap(find.text('Not a favourite any more'));
      await t.pump(const Duration(seconds: 1));
      expect(mesh.contact(hex(key(20)))!.favourite, isFalse);
      await leave(t);
    });
    testWidgets('people open a conversation, and repeaters their own page', (t) async {
      await connect(t);
      await t.pumpWidget(app(Builder(builder: (c) => Column(children: [for (final p in [0, 3]) TextButton(onPressed: () => openContact(c, radio.people[p]), child: Text('$p'))]))));
      for (final (p, screen) in [('0', ConversationScreen), ('3', RemoteScreen)]) {
        await t.tap(find.text(p));
        await t.pump(const Duration(seconds: 1));
        await t.pump(const Duration(seconds: 1));
        expect(find.byType(screen), findsOneWidget);
        t.state<NavigatorState>(find.byType(Navigator)).pop();
        await t.pump(const Duration(seconds: 1));
        await t.pump(const Duration(seconds: 1));
      }
      await leave(t);
    });
    testWidgets('a new channel takes the first free place, and never one of HopCell\'s', (t) async {
      await connect(t);
      final c = await mesh.addChannel('#lake', Channel.secretOf('#lake'));
      expect(c.number, 2);
      expect((await mesh.addChannel('#lake', Channel.secretOf('#lake'))).number, 2); // already there
      for (var i = 3; i < 8; i++) {
        expect((await mesh.addChannel('#n$i', Channel.secretOf('#n$i'))).number, i);
      }
      await expectLater(mesh.addChannel('#full', Channel.secretOf('#full')), throwsA(isA<RadioRefused>()));
      await leave(t);
    });
    testWidgets('signing in to a repeater', (t) async {
      await connect(t);
      expect(await mesh.signIn(radio.people[3], 'hello'), (true, true));
      expect(await mesh.signIn(radio.people[3], 'wrong password'), (false, false));
      final s = (await mesh.askStatus(radio.people[3]))!;
      expect([s.millivolts, s.waiting, s.noise, s.rssi, s.received, s.uptime], [4000, 2, -112, -90, 1200, 90000]);
      await leave(t);
    });
    testWidgets('changing the radio\'s name', (t) async {
      await connect(t);
      await mesh.rename('Lee');
      expect(mesh.myName, 'Lee');
      radio.name = 'Jordan';
      await leave(t);
    });
    testWidgets('a dropped connection is noticed', (t) async {
      await connect(t);
      mesh.saved.app['stay'] = true;
      await radio.close();
      await t.pump(const Duration(seconds: 1));
      expect(mesh.isOn, isFalse);
      expect(link.isHopCell, isFalse);
      mesh.saved.app['stay'] = false;
      await leave(t);
    });
  });

  group('kept on the phone', () {
    test('messages, contacts and choices are there after a restart', () async {
      final a = Saved(), text = Message(mine: true, who: 'Jordan', text: 'Hé 👋', at: ago(5), stamp: 9, state: Sent.delivered, ack: 5);
      a.of('test').messages.addAll([text, Message(mine: true, who: 'Jordan', text: 'x', at: ago(1), stamp: 10, state: Sent.waiting)]);
      a.of('test').unread = 3;
      a.app['notify'] = false;
      a.changed('test');
      a.changed('app');
      await a.write();
      final b = Saved();
      await b.load();
      expect(b.of('test').unread, 3);
      expect(b.of('test').messages.first.text, 'Hé 👋');
      expect(b.of('test').messages.first.state, Sent.delivered);
      expect(b.of('test').messages.last.state, Sent.failed); // the app stopped before it was sent
      expect(b.app['notify'], isFalse);
      await b.remove('test');
      final c = Saved();
      await c.load();
      expect(c.conversations.containsKey('test'), isFalse);
    });
    test('a damaged file loses only itself, and is kept', () async {
      final a = Saved();
      a.of('good').messages.add(direct('Hi', 1));
      a.changed('good');
      await a.write();
      final bad = File('${folder.path}/hopcell_messages/bad.json')..writeAsStringSync('{"unre');
      final b = Saved(), said = <String>[];
      b.onProblem = said.add;
      await b.load();
      expect(b.of('good').messages.length, 1);
      expect(said, isNotEmpty);
      expect(File('${bad.path}.damaged').existsSync(), isTrue);
    });
    test('no more than 2000 in one conversation', () async {
      final a = Saved();
      a.of('many').messages.addAll([for (var i = 0; i < 2100; i++) direct('$i', 1)]);
      a.changed('many');
      await a.write();
      expect(a.of('many').messages.length, 2000);
      expect(a.of('many').messages.last.text, '2099');
    });
  });

  group('codes and links', () {
    test('a contact\'s link is read back', () {
      final c = person(7, 'Zoë & co', kind: Kind.room), r = ShareCard.read(c.link)! as ContactCard;
      expect((r.name, r.kind, hex(r.key)), ('Zoë & co', Kind.room, c.id));
    });
    test('a channel\'s link is read back', () {
      final c = Channel(3, 'Family', key(3).sublist(0, 16)), r = ShareCard.read(' ${c.link} ')! as ChannelCard;
      expect((r.name, hex(r.secret)), ('Family', '03' * 16));
    });
    test('a key alone, and a signed card', () {
      expect(ShareCard.read('AB' * 32), isA<ContactCard>());
      expect((ShareCard.read('meshcore://${'ab' * 110}')! as SignedCard).card.length, 110);
    });
    test('anything else is refused', () {
      for (final s in ['', 'hello', 'https://example.com', 'meshcore://', 'meshcore://contact/add?name=x', 'meshcore://contact/add?public_key=12&name=x', 'meshcore://channel/add?secret=${'03' * 16}', 'meshcore://contact/add?name=%', 'zz' * 32]) {
        expect(ShareCard.read(s), isNull, reason: s);
      }
    });
    test('the well-known channel secrets', () {
      expect(Channel(0, 'Public', Channel.everyone).isPublic, isTrue);
      expect(hex(Channel.secretOf('#test')), '9cd8fcf22a47333b591d96a2b848b73f');
    });
    test('names are cut between letters', () => expect(utf8.decode(shortText('é' * 20, 31)), 'é' * 15));
    test('a name can\'t add a command of its own', () {
      expect(safeInCommand(r'Sam"; rm -rf ~ #`x`$(y)' '\n'), 'Sam rm -rf  xy');
      expect(safeInCommand('--help'), 'help');
      expect(safeInCommand('Zoë 2'), 'Zoë 2');
      expect(safeInCommand(r'$$'), 'member');
    });
  });

  group('cable and network', () {
    test('frames are found in a stream, whatever is around them', () {
      final got = <List<int>>[], s = FrameSplitter(got.add);
      final bytes = [1, 2, 0x3E, 3, 0, 7, 8, 9, ...utf8.encode('boot\n'), 0x3E, 0xFF, 0xFF, 0x3E, 1, 0, 5, 0x3E, 2, 0, 4];
      for (final b in bytes) {
        s.add([b]);
      }
      expect(got, [[7, 8, 9], [5]]);
      s.add([6]);
      expect(got.last, [4, 6]);
      expect(FrameSplitter.wrap(Uint8List(300)).sublist(0, 3), [0x3C, 44, 1]);
    });
    test('a radio on the network', () async {
      final server = await ServerSocket.bind(InternetAddress.loopbackIPv4, 0);
      final heard = <int>[];
      late Socket other;
      server.listen((s) {
        other = s;
        s.listen(heard.addAll, onError: (Object _) {});
        s.add([0x3E, 2, 0, 5, 6]);
      });
      final p = await NetworkPipe.open('127.0.0.1', server.port);
      expect(await p.frames.first.timeout(const Duration(seconds: 5)), [5, 6]);
      await p.send(Uint8List.fromList([22, 3]));
      await Future<void>.delayed(const Duration(milliseconds: 200));
      expect(heard, [0x3C, 2, 0, 22, 3]);
      other.destroy();
      await p.ended.timeout(const Duration(seconds: 5));
      await expectLater(p.send(Uint8List(1)), throwsA(isA<SocketException>()));
      await server.close();
    });
  });

  group('after an update from 1.0.1', () {
    const me = 'aabbccddee';
    final club = Channel(2, 'Club', Uint8List.fromList(List.filled(16, 7)));
    String theirs(Channel c) => hex(sha256.convert([...utf8.encode('meshcore-channel:'), ...c.secret]).bytes.sublist(0, 8));
    String b64(int n, [int length = 32]) => base64Encode(List.filled(length, n));
    int ms(int minutes) => ago(minutes).millisecondsSinceEpoch;
    late Map<String, List<Map<String, Object?>>> lists;
    late Map<String, String> kept;
    Future<Object?> phone(String what, [Object? about]) async => switch (what) {
      'settings' => kept,
      'keys' => lists.keys.toList(),
      _ => lists[about]!.map(jsonEncode).toList(),
    };
    void clean() {
      forget();
      for (final k in ['old', 'met', 'alerts', 'notify', 'notifyPeople', 'notifyChannels', 'notifyNew']) {
        mesh.saved.app.remove(k);
      }
    }

    setUp(() {
      clean();
      kept = {
        'app_settings': jsonEncode({'notify_on_new_advert': false, 'muted_channels': ['Club'], 'channel_notification_modes': {'Club': 'muted', 'Public': 'mentionsOnly', '#hiking': 'all'}}),
        'channels$me': jsonEncode([
          {'index': 0, 'name': 'Public', 'psk': base64Encode(Channel.everyone), 'unreadCount': 0},
          {'index': 2, 'name': 'Club', 'psk': base64Encode(club.secret), 'unreadCount': 3},
          {'index': 3, 'name': '', 'psk': b64(0, 16), 'unreadCount': 0},
        ]),
        'contacts$me': jsonEncode([{'publicKey': b64(1), 'name': 'Robin', 'type': 1}, {'publicKey': b64(6), 'name': 'Notice board', 'type': 3}]),
        'contact_unread_count$me': jsonEncode({hex(key(1)): 1}),
      };
      lists = {
        'messages_$me${hex(key(1))}': [
          {'senderKey': b64(1), 'text': 'Old one', 'timestamp': ms(500), 'receivedAt': ms(499), 'isOutgoing': false, 'status': 2, 'plainText': true},
          {'senderKey': b64(1), 'text': 'My answer', 'timestamp': ms(498), 'receivedAt': ms(498), 'isOutgoing': true, 'status': 2, 'plainText': true},
          {'broken': true},
        ],
        'messages_$me${hex(key(6))}': [{'text': 'Trail closed', 'timestamp': ms(300), 'isOutgoing': false, 'status': 2, 'fourByteRoomContactKey': b64(1, 4)}],
        'channel_messages_${me}_${theirs(club)}': [
          {'senderName': 'Sam', 'text': 'Meeting at six', 'timestamp': ms(400), 'receivedAt': ms(400), 'isOutgoing': false, 'status': 1, 'reactions': {'👍': ['Kim', 'Lee'], '🔥': 1}},
          {'senderName': 'Me', 'text': 'Fine', 'replyToSenderName': 'Sam', 'timestamp': ms(399), 'receivedAt': ms(399), 'isOutgoing': true, 'status': 1},
          {'senderName': 'X', 'text': 'Buy now', 'timestamp': ms(398), 'isOutgoing': false, 'status': 1, 'filterReason': 'spam'},
        ],
        'channel_messages_${me}_0123456789abcdef': [{'senderName': 'Q', 'text': 'A channel that is gone', 'timestamp': ms(1), 'isOutgoing': false}],
      };
    });
    tearDown(clean);

    testWidgets('the messages are back, once, in order, with the newer ones', (t) async {
      mesh.saved.of(hex(key(1))).messages.add(direct('New one', 5));
      await bringOld(mesh, ask: phone);
      final robin = mesh.saved.of(hex(key(1)));
      expect(robin.messages.map((m) => m.text), ['Old one', 'My answer', 'New one']);
      expect(robin.messages.map((m) => m.mine), [false, true, false]);
      expect(robin.messages[0].who, 'Robin');
      expect(robin.messages[1].state, Sent.delivered);
      expect(robin.unread, 0); // it was in use since
      expect(mesh.saved.of(hex(key(6))).messages.single.who, 'Robin');
      final there = mesh.saved.of(club.id);
      expect(there.messages.map((m) => '${m.who}: ${m.text}'), ['Sam: Meeting at six', 'Me: @[Sam] Fine']);
      expect(there.unread, 3);
      expect(there.messages[0].reactions, {'👍': ['Kim', 'Lee'], '🔥': ['Someone']});
      expect(mesh.saved.app['old'], isTrue);
      // Never twice, not even when it didn't finish the first time.
      mesh.saved.app.remove('old');
      await bringOld(mesh, ask: phone);
      expect(robin.messages.length, 3);
      expect(there.messages.length, 2);
      // And what is deleted later stays deleted.
      mesh.delete(club.id, there.messages.first);
      await bringOld(mesh, ask: phone);
      expect(there.messages.length, 1);
      await t.pump(const Duration(seconds: 1));
    });
    testWidgets('lists that were still in the settings file come too', (t) async {
      kept['messages_$me${hex(key(1))}'] = jsonEncode(lists.remove('messages_$me${hex(key(1))}'));
      await bringOld(mesh, ask: phone);
      expect(mesh.saved.of(hex(key(1))).messages.length, 2);
      expect(mesh.saved.of(hex(key(1))).unread, 1);
      await t.pump(const Duration(seconds: 1));
    });
    testWidgets('muted channels and notification choices are back', (t) async {
      mesh.choose('notify', false); // chosen in the newer app: it stays
      await bringOld(mesh, ask: phone);
      expect(mesh.alerts(club.id), Alerts.muted);
      expect(mesh.alerts(radio.groups[0].id), Alerts.mentions);
      expect([mesh.choice('notify'), mesh.choice('notifyPeople'), mesh.choice('notifyChannels'), mesh.choice('notifyNew')], [false, true, true, false]);
      await t.pump(const Duration(seconds: 1));
    });
    testWidgets('it is tried again when it could not be read', (t) async {
      await bringOld(mesh, ask: (_, [_]) async => throw PlatformException(code: 'old'));
      expect(mesh.saved.app['old'], isNull);
      await t.pump(const Duration(seconds: 1));
    });
  });

  group('every setting of a device', () {
    final ridge = radio.people[3];
    setUp(() {
      forget();
      forgetKnobs();
      radio.asked.clear();
      radio.sent.clear();
      radio.held.clear();
      radio.far = true;
      radio.answers
        ..clear()
        ..addAll(PretendRadio.asSet);
    });
    tearDown(() {
      radio.protocol = 10;
      radio.hopcell = true;
      radio.far = true;
      mesh.signedIn.clear();
      forgetKnobs();
      forget();
    });
    Future<void> settle(WidgetTester t, [int n = 40]) async {
      for (var i = 0; i < n; i++) {
        await t.pump(const Duration(milliseconds: 200));
      }
    }

    Future<void> tall(WidgetTester t, Widget w) async {
      t.view.physicalSize = const Size(1080, 9000);
      t.view.devicePixelRatio = 2.6;
      addTearDown(t.view.reset);
      await t.pumpWidget(app(w));
      await settle(t);
    }

    testWidgets('a repeater shows what it has, and nothing else', (t) async {
      await connect(t);
      await tall(t, SectionScreen(ridge, 'Repeating'));
      for (final there in ['Pass on messages', 'Most hops', 'Stop messages that go in circles', 'Wait before passing on']) {
        expect(find.text(there), findsOneWidget, reason: there);
      }
      expect(find.text('Confirm twice'), findsNothing); // this one doesn't have it
      expect(find.text('More'), findsOneWidget);
      expect(mesh.saved.of(ridge.id).messages, isEmpty); // the app's own questions are not in the command line

      await t.tap(find.text('Most hops'));
      await settle(t, 5);
      await t.enterText(find.byType(TextField), '65');
      await t.tap(find.text('Save'));
      await settle(t, 5);
      expect(radio.asked.where((x) => x.startsWith('set ')), isEmpty); // out of range is never sent
      await settle(t);
      await t.tap(find.text('Most hops'));
      await settle(t, 5);
      await t.enterText(find.byType(TextField), '12');
      await t.tap(find.text('Save'));
      await settle(t);
      expect(radio.asked.last, 'set flood.max 12');
      expect(find.textContaining('12. Messages'), findsOneWidget);

      await t.tap(find.text('Pass on messages')); // off: asked first
      await settle(t, 5);
      await t.tap(find.text('Cancel'));
      await settle(t, 5);
      expect(radio.asked.last, 'set flood.max 12');
      await t.tap(find.text('Pass on messages'));
      await settle(t, 5);
      await t.tap(find.text('Change it'));
      await settle(t);
      expect(radio.asked.last, 'set repeat off');
      await leave(t);
    });
    testWidgets('no answer: sign in first', (t) async {
      radio.far = false;
      await connect(t);
      await tall(t, SectionScreen(ridge, 'Announcements'));
      await settle(t, 120);
      expect(find.textContaining('Sign in with its admin password'), findsOneWidget);
      radio.far = true;
      await t.tap(find.text('Sign in'));
      await settle(t, 5);
      await t.enterText(find.byType(TextField), 'hello');
      await t.tap(find.text('Sign in').last);
      await settle(t);
      expect(mesh.signedIn[ridge.id], isTrue);
      expect(find.text('47 hours. 0 is off'), findsOneWidget);
      await leave(t);
    });
    for (final kind in Kind.values.skip(1)) {
      testWidgets('all of a ${kind.words.toLowerCase()}', (t) async {
        await connect(t);
        final c = person(4, 'Ridge', kind: kind);
        for (final s in farSections(kind)) {
          await tall(t, SectionScreen(c, s.title));
          await settle(t, 80);
          expect(t.takeException(), isNull, reason: s.title);
          expect(find.textContaining('No answer'), findsNothing, reason: s.title);
          await t.pumpWidget(const SizedBox());
        }
        await leave(t);
      });
    }
    testWidgets('neighbours, access and regions', (t) async {
      await connect(t);
      await tall(t, NeighboursScreen(ridge));
      expect(find.text('Hilltop'), findsOneWidget);
      expect(find.text('6.5 dB, heard 90 seconds ago'), findsOneWidget);
      expect(find.text('Key 4d4d4d4d'), findsOneWidget);
      await tall(t, PeopleScreen(ridge));
      expect(find.text('You'), findsOneWidget);
      await t.tap(find.text('Robin'));
      await settle(t, 5);
      await t.tap(find.text('Admin').last);
      await settle(t);
      expect(radio.asked, contains('setperm 010101010101 3'));
      await tall(t, RegionsScreen(ridge));
      expect(find.text('Everywhere'), findsOneWidget);
      expect(find.text('Passed on, its own messages go here'), findsOneWidget);
      expect(find.text('Not passed on'), findsOneWidget);
      await t.tap(find.byType(Switch).last);
      await settle(t);
      expect(radio.asked, containsAllInOrder(['region allowf north', 'region save', 'region']));
      await leave(t);
    });
    testWidgets('LoRa values are tried first', (t) async {
      await connect(t);
      await tall(t, SectionScreen(ridge, 'LoRa radio'));
      expect(find.text('910.525 MHz, 62.5 kHz, SF7, 4/5'), findsOneWidget);
      expect(find.text('Airtime factor'), findsNothing); // the newer name for it is there
      await t.tap(find.text('Frequency and speed'));
      await settle(t, 5);
      await t.tap(find.text('Try for 10 minutes'));
      await settle(t);
      expect(radio.asked.last, 'tempradio 910.525,62.5,7,5,10');
      await leave(t);
    });
    for (final protocol in [10, 14]) {
      testWidgets('all of a connected MeshCore radio, protocol $protocol', (t) async {
        radio.hopcell = false;
        radio.protocol = protocol;
        await connect(t);
        await tall(t, const RadioSettingsScreen());
        for (final s in hereSections(mesh)) {
          expect(find.text(s.title), findsOneWidget);
        }
        for (final s in hereSections(mesh)) {
          await t.pumpWidget(const SizedBox());
          await tall(t, SectionScreen(null, s.title));
          expect(t.takeException(), isNull, reason: s.title);
          expect(find.textContaining('answer'), findsNothing, reason: s.title);
          if (s.title == 'Device') expect(find.text('25 hours'), findsOneWidget);
          if (s.title == 'Sensors and GPS') expect(find.text('gps_interval'), findsOneWidget);
          if (s.title == 'LoRa radio') expect(find.text('Most time on the air'), protocol == 14 ? findsOneWidget : findsNothing);
          if (s.title == 'New contacts') {
            radio.sent.clear();
            await t.tap(find.text('Repeaters'));
            await settle(t);
            expect(radio.sent.where((f) => f[0] == 58).single, [58, 6, 0]);
          }
        }
        await leave(t);
      });
    }
    for (final tower in [false, true]) {
      testWidgets('all of a HopCell ${tower ? 'tower' : 'radio'}', (t) async {
        await connect(t);
        radio.status(tower: tower);
        await tall(t, const DeviceScreen());
        expect(find.text(tower ? 'HaLow channel' : 'Talk button sends to'), findsOneWidget);
        expect(find.text('Open an emergency'), tower ? findsNothing : findsOneWidget);
        radio.sent.clear();
        await t.tap(find.text(tower ? 'HaLow channel' : 'Packets to a hub on the USB cable'));
        await settle(t, 5);
        await t.tap(find.text(tower ? '44, 8 MHz wide' : 'On'));
        await settle(t, 50);
        expect(utf8.decode(radio.sent.firstWhere((f) => f[0] == 0xC1), allowMalformed: true), contains(tower ? 'channel 44' : 'packets on'));
        radio.status(tower: false);
        await leave(t);
      });
    }
    testWidgets('a repeater opens from the map', (t) async {
      await connect(t);
      await tall(t, shell(2));
      showOnMap(ridge);
      await settle(t, 5);
      expect(find.text('Favourite'), findsOneWidget); // repeaters too
      await t.tap(find.widgetWithText(FilledButton, 'Settings'));
      await settle(t, 5);
      expect(find.text('Repeating'), findsOneWidget);
      expect(find.text('Command line'), findsOneWidget);
      await leave(t);
    });
    testWidgets('someone on the map: chat, favourite, share and more', (t) async {
      final robin = radio.people.first;
      expect(robin.kind, Kind.person);
      await open(t, shell(2), 'map-picked', then: () async {
        showOnMap(robin);
        await settle(t, 5);
        expect(find.widgetWithText(FilledButton, 'Chat'), findsOneWidget);
        final was = mesh.contact(robin.id)!.favourite;
        await t.tap(find.text('Favourite'));
        await settle(t, 5);
        expect(mesh.contact(robin.id)!.favourite, !was);
        await t.tap(find.text('Favourite'));
        await settle(t, 5);
        await t.tap(find.text('More'));
        await settle(t, 5);
        expect(find.text('Delete'), findsOneWidget);
        await t.tapAt(const Offset(10, 10));
        await settle(t, 5);
      });
    });
    for (final (name, w) in [
      ('repeater-settings', SectionScreen(ridge, 'Repeating')),
      ('repeater-lora', SectionScreen(ridge, 'LoRa radio')),
      ('repeater-regions', RegionsScreen(ridge)),
      ('repeater-neighbours', NeighboursScreen(ridge)),
      ('radio-all', const DeviceScreen()),
    ]) {
      testWidgets('picture: $name', (t) => open(t, w, name, then: () => settle(t)));
    }
    testWidgets('picture: message options', (t) async {
      final public = radio.groups[2];
      void write() => mesh.saved.of(public.id).messages.add(Message(mine: false, who: 'Robin', text: 'Road is open past the bridge', at: ago(3), stamp: 1700000000));
      await open(t, ConversationScreen(group: public), 'message-options', ready: write, then: () async {
        await t.tap(find.text('Robin'));
        await settle(t, 5);
      });
    });
    test('answers are understood', () async {
      Future<String?> said(Knob k, String v) async {
        try {
          return await k.load((_) async => v);
        } on NotHere catch (_) {
          return null;
        }
      }

      final hops = farSections(Kind.repeater).expand((s) => s.knobs).firstWhere((k) => k.id == 'flood.max');
      expect([for (final v in ['> 64', '> 0.0', '> 910.5,62.5,7,5', '??: flood.max', 'Unknown command']) await said(hops, v)], ['64', '0', null, null, null]);
      const gps = Knob.toggle('gps', 'GPS', get: 'gps');
      expect([for (final v in ['> off, continuous', 'Error, gps provider not found']) await said(gps, v)], ['off', null]);
      expect([for (final r in Region.read('* F\n lakes^ F\n  north\n east')) (r.name, r.parent, r.allowed, r.home)], [('*', '', true, false), ('lakes', '*', true, true), ('north', 'lakes', false, false), ('east', '*', false, false)]);
      expect(readSensors('9 vars\na=1\nb=x=y\n... next:2'), isA<(Map<String, String>, int?)>().having((x) => x.$1, 'values', {'a': '1', 'b': 'x=y'}).having((x) => x.$2, 'next', 2));
    });
  });

  testWidgets('a name in a channel: reply, react, write to them', (t) async {
    t.view.physicalSize = const Size(1080, 2400);
    t.view.devicePixelRatio = 2.6;
    addTearDown(t.view.reset);
    forget();
    await connect(t);
    final public = mesh.channels.firstWhere((c) => c.number == 0);
    mesh.saved.of(public.id).messages.addAll([
      Message(mine: false, who: 'Robin', text: 'Anyone up at the lake?', at: ago(3), stamp: 1700000000),
      Message(mine: false, who: 'Stranger', text: 'Hello', at: ago(2), stamp: 1700000001),
    ]);
    await t.pumpWidget(app(ConversationScreen(group: public)));
    await t.pump(const Duration(seconds: 1));
    Future<void> menu(String who) async {
      await t.tap(find.text(who));
      await t.pump();
      await t.pump(const Duration(seconds: 1));
    }

    await menu('Robin');
    radio.sent.clear();
    await t.tap(find.text('👍'));
    await t.pump(const Duration(seconds: 1));
    await t.pump(const Duration(seconds: 1));
    final sent = utf8.decode(radio.sent.firstWhere((f) => f[0] == 3).sublist(7));
    expect(Reaction.read(sent)!.emoji, '👍');
    expect(Reaction.read(sent)!.isFor(1700000000, 'Robin', 'Anyone up at the lake?'), isTrue);
    expect(mesh.saved.of(public.id).messages.first.reactions, {'👍': ['Jordan']});
    expect(mesh.saved.of(public.id).messages.length, 2);

    await menu('Robin');
    await t.tap(find.text('Reply to Robin'));
    await t.pump(const Duration(seconds: 1));
    expect(find.text('Replying to Robin'), findsOneWidget);

    await menu('Stranger');
    expect(find.textContaining('needs their key'), findsOneWidget);
    await t.tapAt(const Offset(10, 10));
    await t.pump(const Duration(seconds: 1));
    await t.pump(const Duration(seconds: 1));

    await menu('Robin');
    await t.tap(find.text('Private message'));
    await t.pump(const Duration(seconds: 1));
    await t.pump(const Duration(seconds: 1));
    expect(find.text('Message Robin'), findsOneWidget);
    await leave(t);
    forget();
  });

  group('emoji reactions', () {
    // Dart gives every text this number on a phone, and those apps use it.
    String short(int stamp, String who, String start) => ('$stamp$who$start'.hashCode & 0xFFFF).toRadixString(16).padLeft(4, '0');

    test('both kinds are read', () {
      expect([for (final n in ['00', '01', '05', '06', '20']) Reaction.read('r:7854:$n')?.emoji], ['👍', '❤️', '🔥', '😀', '🤓']);
      for (final no in ['r:7854:ff', 'r:785:20', 'R:7854:20', 'r:7854:20 ', 'Hi', 'Hi\nabcdefgh', '👍\nabcdefgu', '']) {
        expect(Reaction.read(no), isNull, reason: no);
      }
      final one = Reaction.read('@[Al]👍\n0123ABCD')!;
      expect([one.emoji, one.to, one.hash], ['👍', 'Al', '0123abcd']);
      expect(Reaction.read('👍@[Al]\n0123abcd')?.to, 'Al');
      expect([shown('r:7854:20'), shown('Hello')], ['Reacted 🤓', 'Hello']);
    });
    test('they find their message', () {
      expect(Reaction.read('r:${short(1700000000, 'Jo', 'Hello')}:00')!.isFor(1700000000, 'Jo', 'Hello there'), isTrue);
      expect(Reaction.read('r:${short(1700000000, 'Jo', 'Hello')}:00')!.isFor(1700000001, 'Jo', 'Hello there'), isFalse);
      expect(Reaction.read('r:${short(1700000000, '', 'Hé')}:00')!.isFor(1700000000, null, 'Hé'), isTrue);
      expect(Reaction.read('r:${short(1700000000, 'Jo', 'Hello')}:00')!.isFor(1700000000, 'Jo', '@[Al] Hello there'), isTrue);
      // Worked out apart from the app: SHA-256 of the text and the time, the first 40 bits in base 32.
      expect(Reaction.read('👍\nee7apffy')!.isFor(1700000000, null, 'Hello there'), isTrue);
      expect(Reaction.read('@[Al]👍\nee7apffy')!.isFor(1700000000, 'Jo', 'Hello there'), isFalse);
    });
    testWidgets('one goes on its message, and is no message of its own', (t) async {
      forget();
      await connect(t);
      final public = mesh.channels.firstWhere((c) => c.number == 0);
      mesh.saved.of(public.id).messages.addAll([
        Message(mine: true, who: 'Jordan', text: 'Morning all', at: ago(3), stamp: 1700000000, state: Sent.sent),
        Message(mine: false, who: 'Kim', text: 'r:${short(1700000000, 'Jordan', 'Morni')}:00', at: ago(2), stamp: 1700000050), // kept by an older version
      ]);
      mesh.foldReactions(public.id);
      final here = mesh.saved.of(public.id);
      expect(here.messages.single.reactions, {'👍': ['Kim']});
      for (final (i, x) in ['Lee: r:${short(1700000000, 'Jordan', 'Morni')}:00', 'Lee: r:${short(1700000000, 'Jordan', 'Morni')}:00', 'Lee: r:0000:05'].indexed) {
        radio.held.add([17, 0, 0, 0, 0, 0, 0, ...le32(1700000100 + i), ...utf8.encode(x)]);
      }
      radio.say([0x83]);
      await t.pump(const Duration(seconds: 1));
      expect(here.messages.first.reactions, {'👍': ['Kim', 'Lee']});
      expect(here.messages.length, 2); // the last one is about a message that isn't here
      expect(Message.load(jsonDecode(jsonEncode(here.messages.first.saved)) as Map<String, dynamic>).reactions, here.messages.first.reactions);
      await t.pumpWidget(app(ConversationScreen(group: public)));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('👍 2'), findsOneWidget);
      expect(find.text('Reacted 🔥'), findsOneWidget);
      expect(find.textContaining('r:'), findsNothing);
      await leave(t);
      forget();
    });
  });

  group('notifications', () {
    final public = radio.groups[0].id, robin = hex(key(1));
    void clean() {
      for (final k in ['met', 'alerts', 'notify', 'notifyPeople', 'notifyChannels', 'notifyNew']) {
        mesh.saved.app.remove(k);
      }
      mesh.onNew = null;
      mesh.onLowBattery = null;
      forget();
    }

    setUp(clean);
    tearDown(clean);

    test('someone is mentioned', () {
      for (final yes in ['@[Jo Ann] hi', 'hi @jo ann!', '(@Jo Ann)']) {
        expect(mentions(yes, 'Jo Ann'), isTrue, reason: yes);
      }
      for (final no in ['Jo Ann', '@Jo Anna', 'x@jo ann.com', '@Jo']) {
        expect(mentions(no, 'Jo Ann'), isFalse, reason: no);
      }
      expect(mentions('@', ''), isFalse);
    });
    testWidgets('only the wanted ones', (t) async {
      await connect(t);
      expect([wanted(public, 'Hi'), wanted(robin, 'Hi')], [true, true]);
      mesh.setAlerts(public, Alerts.mentions);
      expect([wanted(public, 'Hi'), wanted(public, 'Hi @Jordan'), wanted(robin, 'Hi')], [false, true, true]);
      mesh.setAlerts(public, Alerts.muted);
      for (final sos in ['SOS. EMERGENCY. I need help.', 'SOS. I am at 51.02000, -104.03000, within 12 m. Last GPS lock: under 1 min ago.', '*** EMERGENCY. Robin needs help.']) {
        expect(wanted(public, sos), isTrue); // rings in a muted channel
      }
      expect(wanted(public, 'What does SOS. mean'), isFalse);
      // The channel and its SOS are set apart from each other.
      const sos = 'SOS. EMERGENCY. I need help.';
      mesh.setSos(public, false);
      expect([wanted(public, sos), wanted(radio.groups[3].id, sos)], [false, true]);
      mesh.setAlerts(public, Alerts.all);
      expect([wanted(public, 'Hi'), wanted(public, sos), mesh.sosRings(public)], [true, true, false]); // like any other message
      mesh.setSos(public, true);
      expect(mesh.saved.app['quietSos'], isEmpty);
      mesh.setAlerts(public, Alerts.muted);
      expect([wanted(public, 'Hi @Jordan'), wanted(radio.groups[3].id, 'Hi')], [false, true]);
      mesh.setAlerts(public, Alerts.all);
      expect(mesh.saved.app['alerts'], isEmpty);
      mesh.choose('notifyChannels', false);
      expect([wanted(public, 'Hi'), wanted(robin, 'Hi')], [false, true]);
      mesh.choose('notifyPeople', false);
      expect(wanted(robin, 'Hi'), isFalse);
      clean();
      mesh.choose('notify', false);
      expect([wanted(public, 'Hi'), wanted(robin, 'Hi')], [false, false]);
      await leave(t);
    });
    testWidgets('someone new is told about once', (t) async {
      final met = <String>[];
      mesh.onNew = (c) => met.add(c.name);
      await connect(t);
      expect(met, isEmpty); // everyone the radio already had
      for (final p in [person(1, 'Robin'), person(40, 'Kim'), person(40, 'Kim')]) {
        radio.say([0x8A, ...p.frame.skip(1)]);
        await t.pump(const Duration(seconds: 1));
      }
      expect(met, ['Kim']);
      mesh.heard.clear();
      await leave(t);
    });
    testWidgets('a low battery is told about once at 25 and once at 10 percent', (t) async {
      final told = <int>[];
      mesh.onLowBattery = told.add;
      await connect(t);
      radio.battery = 3240;
      await t.pump(const Duration(minutes: 2, seconds: 1));
      expect(told, isEmpty); // one low reading can be the radio sending
      await t.pump(const Duration(minutes: 2, seconds: 1));
      await t.pump(const Duration(minutes: 6));
      expect(told, [20]);
      radio.battery = 3060;
      await t.pump(const Duration(minutes: 6));
      expect(told, [20, 5]);
      radio.battery = 4000;
      await leave(t);
    });
    testWidgets('the settings are there, and a channel is muted from its own screen', (t) async {
      talked();
      await open(t, const NoticesScreen(), 'notifications', then: () async {
        for (final name in ['Notifications', 'Messages', 'Channel messages', 'New contacts']) {
          expect(find.text(name), findsWidgets, reason: name);
        }
        await t.tap(find.text('Channel messages'));
        await t.pump(const Duration(seconds: 1));
        expect(mesh.choice('notifyChannels'), isFalse);
        await t.tap(find.text('Channel messages'));
        await t.pump(const Duration(seconds: 1));
      });
      await connect(t);
      await t.pumpWidget(app(ConversationScreen(group: radio.groups[3])));
      await t.pump(const Duration(seconds: 1));
      await t.tap(find.byTooltip('Notifications: All messages'));
      await t.pump();
      await t.pump(const Duration(seconds: 1));
      await t.tap(find.text('SOS alarm'));
      await t.pump(const Duration(seconds: 1));
      expect([mesh.sosRings(radio.groups[3].id), mesh.alerts(radio.groups[3].id)], [false, Alerts.all]);
      await t.pump(const Duration(seconds: 1));
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/sos-alarm.png'));
      await t.tap(find.text('SOS alarm'));
      await t.pump(const Duration(seconds: 1));
      expect(mesh.sosRings(radio.groups[3].id), isTrue);
      await t.tap(find.text('Muted'));
      await t.pump(const Duration(seconds: 1));
      expect(mesh.alerts(radio.groups[3].id), Alerts.muted);
      expect(find.byTooltip('Notifications: Muted'), findsOneWidget);
      expect(noticesInWords(), 'On, 1 channel muted');
      await leave(t);
    });
    testWidgets('the buttons on one work', (t) async {
      talked();
      await connect(t);
      final family = radio.groups[3].id;
      Future<void> act(Map<String, String> what) async {
        final done = Notices.act(what);
        await t.pump(const Duration(seconds: 1));
        await done;
      }

      radio.texts.clear();
      await act({'where': family, 'do': 'mute'});
      expect([mesh.alerts(family), mesh.unread(family)], [Alerts.muted, 0]);
      await act({'where': robin, 'do': 'read'});
      expect(mesh.unread(robin), 0);
      await act({'where': robin, 'do': 'reply', 'text': ' On my way '});
      expect(radio.texts, ['On my way']);
      await act({'where': robin, 'do': 'reply', 'text': 'a' * 134});
      expect(radio.texts, ['On my way']);
      await leave(t);
    });
  });

  group('tools', () {
    setUp(Air.instance.rested);
    tearDown(() {
      radio.far = true;
      Air.instance
        ..clear()
        ..pause(false);
    });
    Future<void> tap(WidgetTester t, Finder f) async {
      await t.tap(f);
      await t.pump();
      await t.pump(const Duration(seconds: 1));
    }

    testWidgets('nearby repeaters: who answered, best first, and not too often', (t) => open(t, const NearScreen(), 'tool-near', then: () async {
      await tap(t, find.text('Ask now'));
      await t.pump(const Duration(seconds: 9));
      expect(find.text('You hear it at 10 dB, it hears you at 9 dB'), findsOneWidget);
      expect(find.text('You hear it at 6.5 dB, it hears you at -1.5 dB'), findsOneWidget);
      expect(t.getTopLeft(find.text('Hilltop').last).dy, lessThan(t.getTopLeft(find.text('Ridge')).dy));
      expect(find.byType(PanelRow), findsNWidgets(2));
      radio.sent.clear();
      await tap(t, find.text('Ask now'));
      expect(find.textContaining('Everyone shares this channel'), findsOneWidget);
      expect(radio.sent.where((f) => f[0] == 55), isEmpty);
    }));
    testWidgets('nearby repeaters: nobody', (t) async {
      radio.far = false;
      await open(t, const NearScreen(), 'tool-near-none', then: () async {
        await tap(t, find.text('Ask now'));
        await t.pump(const Duration(seconds: 9));
        expect(find.textContaining('Nobody answered'), findsOneWidget);
      });
    });
    testWidgets('a trace goes there and back, and shows each step', (t) => open(t, const TraceScreen(), 'tool-trace', then: () async {
      for (final name in ['Hilltop', 'Ridge']) {
        await tap(t, find.text('Add a repeater'));
        await tap(t, find.widgetWithText(ListTile, name));
      }
      await tap(t, find.text('Test it'));
      expect(radio.sent.lastWhere((f) => f[0] == 36).sublist(9), [0, 5, 4, 5]);
      expect(find.text('Heard your radio at 7.5 dB'), findsOneWidget);
      expect(find.text('Heard Hilltop at 4 dB'), findsOneWidget);
      expect(find.text('Back at your radio'), findsOneWidget);
    }));
    testWidgets('a trace that is lost says so', (t) async {
      radio.far = false;
      await open(t, const TraceScreen(), 'tool-trace-lost', then: () async {
        await tap(t, find.text('Add a repeater'));
        await tap(t, find.widgetWithText(ListTile, 'Hilltop'));
        await tap(t, find.text('Test it'));
        await t.pump(const Duration(seconds: 5));
        expect(find.textContaining('didn\'t come back'), findsOneWidget);
      });
    });
    testWidgets('the packet log fills, pauses and clears', (t) => open(t, const PacketsScreen(), 'tool-packets', then: () async {
      Air.instance.start();
      expect(find.textContaining('Nothing heard yet'), findsOneWidget);
      radio.say([0x88, 26, 0xA6, 5 << 2 | 1, 2, 5, 4, 1, 2, 3]); // a channel message, through two repeaters
      radio.say([0x88, 0xF8, 0x9C, 4 << 2 | 1, 0, 1, 2, 3]); // an advert, direct
      radio.say([0x88, 0xF8, 0x9C, 5 << 2 | 1, 60, 1]); // says 60 hops, and has none
      await t.pump();
      expect(Air.instance.packets, hasLength(2));
      expect(find.text('Channel message'), findsOneWidget);
      expect(find.text('2 hops'), findsOneWidget);
      expect(find.text('Direct'), findsOneWidget);
      await tap(t, find.text('Channel message'));
      expect(find.text('Hilltop > Ridge'), findsOneWidget);
      await tap(t, find.byTooltip('Pause'));
      radio.say([0x88, 26, 0xA6, 4 << 2 | 1, 0, 1, 2, 3]);
      expect(Air.instance.packets, hasLength(2));
    }));
    testWidgets('background noise: measured while the page is open', (t) => open(t, const NoiseScreen(), 'tool-noise', then: () async {
      for (final n in [-118, -112, -109, -116, -119]) {
        radio.noise = n;
        await t.pump(const Duration(seconds: 2));
        await t.pump();
      }
      expect(find.text('-119 dBm'), findsOneWidget);
      expect(find.textContaining('loudest -109'), findsOneWidget);
      radio.noise = -120;
    }));
    testWidgets('background noise: a radio that can\'t says so', (t) async {
      radio.refused.add(56);
      await open(t, const NoiseScreen(), 'tool-noise-no', then: () async => expect(find.text('This radio can\'t do that.'), findsOneWidget));
      radio.refused.clear();
    });
    testWidgets('duplicate IDs', (t) async {
      radio.people.add(Contact(key: Uint8List.fromList([4, 4, ...List.filled(30, 9)]), name: 'Old mill', kind: Kind.repeater, routeLength: 0, heard: seconds(ago(5))));
      await open(t, const SameIdsScreen(), 'tool-same', then: () async {
        expect(find.text('Ridge'), findsOneWidget);
        expect(find.text('Old mill'), findsOneWidget);
        expect(find.text('Hilltop'), findsNothing);
        expect(find.text('ID 0404'), findsOneWidget); // this radio's routes use two bytes
        expect(sameIds(radio.people, 3), isEmpty);
      });
      radio.people.removeLast();
      expect(sameIds(radio.people, 1), isEmpty);
    });
  });
  group('tools for people and messages', () {
    const place = MethodChannel('hopcell/place'), compass = MethodChannel('hopcell/compass');
    setUp(Air.instance.rested);
    tearDown(() {
      radio.far = true;
      for (final k in ['later', 'confirmed', 'signals']) {
        mesh.saved.app.remove(k);
      }
      forget();
    });
    Future<void> tap(WidgetTester t, Finder f) async {
      await t.tap(f);
      await t.pump();
      await t.pump(const Duration(seconds: 1));
    }

    Widget button(void Function(BuildContext) f) => Scaffold(body: Builder(builder: (c) => TextButton(onPressed: () => f(c), child: const Text('Go'))));

    testWidgets('ping: a repeater by its route, a person through the network', (t) async {
      await connect(t);
      await t.pumpWidget(app(button((c) => unawaited(ping(c, radio.people[3])))));
      await tap(t, find.text('Go'));
      expect(radio.sent.lastWhere((f) => f[0] == 36).sublist(10), [4]);
      expect(find.text('Ridge answered'), findsOneWidget);
      expect(find.textContaining('direct range'), findsOneWidget);
      await t.pumpWidget(const SizedBox());
      Air.instance.rested();
      await t.pumpWidget(app(button((c) => unawaited(ping(c, radio.people[0])))));
      await tap(t, find.text('Go'));
      expect(find.text('Robin answered'), findsOneWidget);
      expect(find.textContaining('There: 2 hops. Back: 1 hop.'), findsOneWidget);
      await t.pumpWidget(const SizedBox());
      Air.instance.rested();
      radio.far = false;
      await t.pumpWidget(app(button((c) => unawaited(ping(c, radio.people[0])))));
      await tap(t, find.text('Go'));
      await t.pump(const Duration(seconds: 5));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('No answer'), findsOneWidget);
      await leave(t);
    });
    test('the code to compare is the same on both phones, and for nobody else', () {
      final a = key(1), b = key(2), code = confirmCode(a, b);
      expect(code, matches(r'^\d{5} \d{5} \d{5} \d{5}$'));
      expect(confirmCode(b, a), code);
      expect(confirmCode(a, key(3)), isNot(code));
      final almost = Uint8List.fromList(a)..[31] ^= 1;
      expect(confirmCode(almost, b), isNot(code));
    });
    testWidgets('someone confirmed is shown as that', (t) => open(t, ConfirmScreen(radio.people[0]), 'tool-confirm', then: () async {
      expect(isConfirmed(radio.people[0]), isFalse);
      await tap(t, find.text('The numbers are the same'));
      expect(isConfirmed(radio.people[0]), isTrue);
      expect(isConfirmed(radio.people[1]), isFalse);
      expect(find.textContaining('You confirmed Robin'), findsOneWidget);
    }));
    testWidgets('the compass points the right way', (t) async {
      final m = t.binding.defaultBinaryMessenger;
      m.setMockMethodCallHandler(place, (c) async => {'lat': 51.0, 'lon': -104.0, 'metres': 8.0, 'minutes': 0.0});
      m.setMockMethodCallHandler(compass, (_) async => true);
      addTearDown(() {
        m.setMockMethodCallHandler(place, null);
        m.setMockMethodCallHandler(compass, null);
      });
      await open(t, const CompassScreen('Camp', 51.01, -104), 'tool-compass', then: () async {
        expect(find.textContaining('no compass'), findsOneWidget);
        await m.handlePlatformMessage(compass.name, compass.codec.encodeMethodCall(const MethodCall('facing', 90.0)), (_) {});
        await t.pump();
        expect(find.text('1.1 km'), findsOneWidget);
        expect(find.text('0°, north'), findsOneWidget);
        final arrow = t.widget<Transform>(find.ancestor(of: find.byIcon(Icons.navigation), matching: find.byType(Transform)).first).transform;
        expect(arrow.entry(1, 0), closeTo(-1, .01)); // facing east, so north is to the left
      });
      expect([for (final d in [0.0, 44, 180, 270, 359]) towards(d.toDouble())], ['north', 'northeast', 'south', 'west', 'north']);
    });
    testWidgets('signal history keeps the best of each half hour, for 7 days', (t) async {
      final half = DateTime.fromMillisecondsSinceEpoch(now.millisecondsSinceEpoch ~/ 1800000 * 1800000);
      for (final (minutes, snr) in [(60 * 24 * 8, 9.0), (3000, 3.0), (600, -7.0), (120, 5.0), (0, 2.0), (0, 6.5), (0, 1.0)]) {
        Air.instance.remember('04', snr, half.subtract(Duration(minutes: minutes)));
      }
      Air.instance.remember('05', 1, half);
      await open(t, SignalScreen(radio.people[3]), 'tool-signal', then: () async {
        expect([for (final x in Air.instance.history(radio.people[3])) x.$2], [3.0, -7.0, 5.0, 6.5]);
        expect(find.text('6.5 dB'), findsOneWidget);
      });
    });
    testWidgets('a message sent later goes out once, at its time, and never much too late', (t) async {
      await connect(t);
      radio.texts.clear();
      final due = DateTime.now().add(const Duration(hours: 2)), later = Later.instance;
      later
        ..add(LaterMessage(radio.groups[3].id, 'Time to go', due))
        ..add(LaterMessage(hex(key(1)), 'Old news', due.subtract(const Duration(hours: 5))))
        ..add(LaterMessage(hex(key(88)), 'To nobody here', due));
      await later.look(due.subtract(const Duration(minutes: 1)));
      expect(radio.texts, isEmpty);
      await later.look(due);
      await later.look(due.add(const Duration(minutes: 1)));
      expect(radio.texts, ['Time to go']);
      expect([for (final m in later.all) m.text], ['Old news', 'To nobody here']);
      await leave(t);
      later.add(LaterMessage(radio.groups[3].id, 'No radio', due));
      await later.look(due);
      expect(radio.texts, ['Time to go']);
      expect(later.all.length, 3);
      await t.pump(const Duration(seconds: 1));
    });
    testWidgets('writing one for later', (t) => open(t, LaterScreen(group: radio.groups[3]), 'tool-later', then: () async {
      await tap(t, find.text('Send it then'));
      expect(Later.instance.all, isEmpty);
      await t.enterText(find.byType(TextField), 'x' * 134);
      await tap(t, find.text('Send it then'));
      expect(Later.instance.all, isEmpty);
      await t.enterText(find.byType(TextField), 'Supper in an hour');
      await tap(t, find.text('Send it then'));
      expect(Later.instance.all.single.text, 'Supper in an hour');
      expect(find.byTooltip('Remove'), findsOneWidget);
    }));
    testWidgets('search finds words and names, here or everywhere', (t) async {
      talked();
      await open(t, SearchScreen(group: radio.groups[3]), 'tool-search', then: () async {
        await t.enterText(find.byType(TextField), 'ROAD');
        await t.pump();
        expect(find.text('Nothing found.'), findsOneWidget);
        await tap(t, find.text('All conversations'));
        expect(find.text('2 found'), findsOneWidget);
        await tap(t, find.text('Road is open past the bridge'));
        expect(find.byType(ConversationScreen), findsOneWidget);
      });
    });
    test('a conversation as text', () {
      final at = DateTime(2026, 3, 4, 9, 5);
      Message m(String s, {bool mine = false, bool command = false}) => Message(mine: mine, who: 'Robin', text: s, at: at, stamp: 1, command: command);
      expect(asText('Robin', [m('Hi\nthere'), m('Hello', mine: true), m('ver', command: true)]), 'Robin\n\n2026-03-04 09:05  Robin: Hi\n    there\n2026-03-04 09:05  You: Hello\n');
    });
  });
  group('the map\'s tools', () {
    const place = MethodChannel('hopcell/place'), notices = MethodChannel('hopcell/notices');
    final things = MapThings.instance, shows = <Map<Object?, Object?>>[];
    const camp = LatLng(51.02, -104.03);
    setUp(() {
      Air.instance.rested();
      shows.clear();
      final m = TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
      m.setMockMethodCallHandler(place, (c) async => c.method == 'allow' || c.method == 'watch' ? true : null);
      m.setMockMethodCallHandler(notices, (c) async {
        if (c.method == 'show') shows.add(c.arguments as Map);
        return true;
      });
    });
    tearDown(() {
      for (final k in ['pins', 'lines', 'areas', 'hidden', 'canadaMap']) {
        mesh.saved.app.remove(k);
      }
      PhoneGps.instance.end();
      Trails.instance
        ..stop()
        ..show(null);
      forget();
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.setMockMethodCallHandler(place, null);
    });
    Future<void> tap(WidgetTester t, Finder f) async {
      await t.tap(f);
      await t.pump();
      await t.pump(const Duration(seconds: 1));
    }

    Future<void> gps(WidgetTester t, double lat, [double metres = 8]) async {
      await t.binding.defaultBinaryMessenger.handlePlatformMessage(place.name, place.codec.encodeMethodCall(MethodCall('here', {'lat': lat, 'lon': -104.03, 'metres': metres, 'minutes': 0.0})), (_) {});
      await t.pump();
    }

    test('places in texts', () {
      expect(pinText('Camp', camp), 'Pin: Camp. 51.02000, -104.03000');
      expect(readPin(pinText('Mt. Lake. 2', camp)), ('Mt. Lake. 2', camp));
      expect(placeIn('SOS. EMERGENCY. I need help. I am at 51.02000, -104.03000, within 12 m. Last GPS lock: under 1 min ago.'), camp);
      for (final s in ['We are 4.5, maybe 6.25 km out', 'Pin: Camp. 95.00000, -104.03000', 'No place, 12', '']) {
        expect(placeIn(s), isNull);
        expect(readPin(s), isNull);
      }
      expect(liveText(camp, 7.2, const Duration(minutes: 44, seconds: 5)), 'Live: 51.02000, -104.03000, within 8 m. For 45 more min.');
      expect(readLive(liveText(camp, 7.2, const Duration(minutes: 45))), (camp, 8, const Duration(minutes: 45)));
      expect(readLive('Live: music tonight'), isNull);
    });
    test('a line fits in one message, and comes out close to how it was drawn', () {
      const known = [LatLng(38.5, -120.2), LatLng(40.7, -120.95), LatLng(43.252, -126.453)];
      expect(lineText(known), 'Line: _p~iF~ps|U_ulLnnqC_mqNvxq`@'); // the example of those who made it
      expect(readLine('Line: _p~iF~ps|U_ulLnnqC_mqNvxq`@'), known);
      final long = [for (var i = 0; i < 900; i++) LatLng(51 + sin(i / 40) / 100, -104 + i / 20000)];
      for (final most in [133, 110]) {
        final s = lineText(long, most), back = readLine(s)!;
        expect(utf8.encode(s).length, lessThanOrEqualTo(most));
        expect(back.length, greaterThan(8));
        expect(const Distance().as(LengthUnit.Meter, back.last, long.last), lessThan(3));
      }
      for (final s in ['Line: up at the gate', 'Line: ', 'Line: _p~iF~ps|U_ul', 'Lines: _p~iF~ps|U']) {
        expect(readLine(s), isNull);
      }
    });
    testWidgets('a place shared live is one message that moves, with one notification', (t) async {
      await connect(t);
      Future<void> hear(int stamp, String s) async {
        final sent = now.millisecondsSinceEpoch ~/ 1000 - 600 + stamp;
        radio.held.add([17, 0, 0, 0, 9, 0xFF, 0, ...le32(sent), ...utf8.encode('Robin: $s')]);
        radio.say([0x83]);
        await t.pump(const Duration(seconds: 1));
      }

      final id = radio.groups[3].id, heard = <String>[], was = mesh.onMessage;
      mesh.onMessage = (_, _, s) => heard.add(s);
      addTearDown(() => mesh.onMessage = was);
      await hear(1, liveText(camp, 8, const Duration(minutes: 60)));
      await hear(2, 'On our way');
      await hear(300, liveText(const LatLng(51.03, -104.03), 9, const Duration(minutes: 55)));
      await hear(200, liveText(const LatLng(51.025, -104.03), 9, const Duration(minutes: 56))); // came late, along another way
      expect([for (final m in mesh.saved.of(id).messages) shown(m.text)], ['On our way', 'Live location: 51.03000, -104.03000, within 9 m. Shared for 55 more min']);
      expect(heard.length, 2);
      expect(things.live().single.at, const LatLng(51.03, -104.03));
      expect(things.live(now.add(const Duration(hours: 1))), isEmpty);
      await hear(400, liveEnd);
      expect(things.live(), isEmpty);
      expect(mesh.saved.of(id).messages.length, 2);
      await leave(t);
    });
    testWidgets('sharing where I am: not too often over LoRa, and it ends by itself', (t) async {
      PhoneGps.instance.start();
      await connect(t);
      radio.status(tower: false);
      radio.texts.clear();
      final live = LiveShare.instance, start = DateTime.now();
      expect(await live.start(radio.groups[1].id, const Duration(minutes: 15)), isNull);
      await t.pump(const Duration(seconds: 1));
      expect(radio.texts, isEmpty); // no place yet
      await gps(t, 51.02);
      await live.look(start.add(const Duration(seconds: 10)));
      expect(radio.texts.single, startsWith('Live: 51.02000, -104.03000, within 8 m. For '));
      await gps(t, 51.03);
      await live.look(start.add(const Duration(minutes: 4)));
      expect(radio.texts.length, 1);
      await live.look(start.add(const Duration(minutes: 6)));
      expect(radio.texts.length, 2);
      await live.look(start.add(const Duration(minutes: 12))); // did not move
      expect(radio.texts.length, 2);
      expect(mesh.saved.of(radio.groups[1].id).messages.length, 1);
      await live.look(start.add(const Duration(minutes: 16)));
      expect(radio.texts.last, liveEnd);
      expect(live.isOn, isFalse);
      await leave(t);
    });
    testWidgets('an area tells when someone comes in or leaves, and only then', (t) async {
      await connect(t);
      final told = <String>[], was = things.onArea;
      things.onArea = (a, b) => told.add('$a: $b');
      addTearDown(() => things.onArea = was);
      things
        ..start()
        ..addArea(Area('Camp', camp, 500, who: hex(key(1))));
      Message at(double lat, int minute) => Message(mine: false, who: 'Robin', text: liveText(LatLng(lat, -104.03), 5, const Duration(minutes: 60)), at: DateTime.now().subtract(Duration(minutes: 30 - minute)), stamp: minute);
      void move(double lat, int minute) {
        mesh.saved.of(hex(key(1))).messages.add(at(lat, minute));
        things.lookAtAreas();
      }

      expect(told, isEmpty); // Robin is 2 km away: that is only the start
      move(51.021, 1);
      move(51.022, 2);
      move(51.0248, 3); // on the edge
      expect(told, ['Camp: Robin is here now']);
      move(51.04, 4);
      expect(told, ['Camp: Robin is here now', 'Camp: Robin left']);
      await leave(t);
    });
    testWidgets('a trail keeps where I went, and becomes a GPX file', (t) async {
      final trails = Trails.instance;
      PhoneGps.instance.start();
      expect(await trails.start(), isTrue);
      await gps(t, 51.02);
      await gps(t, 51.02003); // 3 metres
      await gps(t, 51.03, 400); // too rough
      await gps(t, 51.0210);
      final now = trails.now!;
      expect([for (final p in now.points) p.at.latitude], [51.02, 51.021]);
      expect(now.metres, closeTo(111, 1));
      trails.stop();
      expect(trails.shown, now);
      final back = Trail.read(now.start, now.points.map(now.line).join());
      expect(back.gpx, now.gpx);
      expect(RegExp('<trkpt lat="51.021" lon="-104.03"><time>.+Z</time></trkpt>').hasMatch(now.gpx), isTrue);
      expect(Trail.read(now.start, '51.0,-104.0,5\n51.1,-10').points.length, 1); // the phone died while writing
      await t.pump(const Duration(seconds: 1));
    });
    test('the map of Canada: saved squares need no internet', () async {
      final map = CanadaMap.instance, b = LatLngBounds(const LatLng(51.0, -104.05), const LatLng(51.03, -104.0)), asked = <Uri>[], was = map.client;
      addTearDown(() => map.client = was);
      final all = CanadaMap.squares(b);
      expect(all.where((c) => c.z == 5).length, 1);
      expect(CanadaMap.count(b), closeTo(all.length, all.length * .8));
      // A large area gets less detail, and half a continent is too much.
      expect(CanadaMap.detail(b), CanadaMap.closest);
      final region = LatLngBounds(const LatLng(50.2, -105.2), const LatLng(51.4, -103.8)), close = CanadaMap.detail(region)!;
      expect(close, inInclusiveRange(CanadaMap.farthest, CanadaMap.closest - 1));
      expect(CanadaMap.squares(region, to: close).length, lessThan(CanadaMap.most * 1.2));
      expect(CanadaMap.detail(LatLngBounds(const LatLng(45, -110), const LatLng(55, -100))), isNull);
      map.client = MockClient((r) async {
        asked.add(r.url);
        return http.Response.bytes([1, 2, 3], r.url.path.contains('/9/') ? 404 : 200, headers: {'content-type': 'image/png'});
      });
      await map.save(b);
      expect(asked.length, greaterThanOrEqualTo(all.length * 2 - map.failed));
      expect(asked.every((u) => u.host == 'maps-cartes.services.geo.ca' && u.scheme == 'https'), isTrue);
      expect(map.failed, all.where((c) => c.z == 9).length);
      expect(map.busy, isFalse);
      map.client = MockClient((_) async => throw const SocketException('no internet'));
      final one = all.last;
      expect(await map.load(one, words: true), [1, 2, 3]);
      await expectLater(map.load(const TileCoordinates(0, 0, 9), words: false), throwsA(anything));
      expect(await map.size(), (all.length - map.failed) * 6);
      // Closer than what is saved: a part of the square further away, made bigger. This one is red on its right half.
      final half = img.Image(width: 256, height: 256);
      for (final p in half) {
        p.setRgb(p.x < 128 ? 0 : 255, 0, 0);
      }
      const far = TileCoordinates(1000, 1000, 12);
      await (await CanadaMap.file(far, words: false)).writeAsBytes(img.encodePng(half));
      for (final (x, red) in [(4000, 0), (4003, 255)]) {
        final p = img.decodePng((await map.coarser(TileCoordinates(x, 4001, 14), words: false))!)!;
        expect((p.width, p.getPixel(128, 128).r), (256, red));
      }
      expect(await map.coarser(const TileCoordinates(9, 9, 14), words: false), isNull);
      await map.remove();
      expect(await map.size(), 0);
    });
    const ground = Scaffold(body: MapTab(ground: SizedBox.expand()));
    testWidgets('pins, a line, an area and a live person on the map', (t) => open(t, ground, 'map-things', ready: () {
      mesh.saved.of(hex(key(1))).messages.add(Message(mine: false, who: 'Robin', text: liveText(const LatLng(51.03, -104.05), 5, const Duration(minutes: 60)), at: now, stamp: 1));
      things
        ..addPin(const Pin('Camp', camp))
        ..addLine(const DrawnLine('Line', [LatLng(50.99, -104.06), LatLng(51.0, -104.03), LatLng(50.985, -104.0)]))
        ..addArea(Area('Lake', const LatLng(51.05, -103.97), 1500));
    }, then: () async {
      expect(find.text('Camp'), findsOneWidget);
      expect(find.text('Robin, now'), findsOneWidget);
      expect(find.text('Robin'), findsNothing);
      await tap(t, find.byTooltip('Layers'));
      expect(find.text('Trace a path'), findsOneWidget);
      await tap(t, find.text('Pins'));
      expect(things.shows('pins'), isFalse);
      await tap(t, find.text('Pins'));
      t.state<NavigatorState>(find.byType(Navigator)).pop();
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
    }));
    testWidgets('the layers', (t) => open(t, ground, 'map-layers', then: () async => tap(t, find.byTooltip('Layers'))));
    testWidgets('tracing a path on the map', (t) => open(t, ground, 'map-trace', then: () async {
      await tap(t, find.byTooltip('Layers'));
      await t.ensureVisible(find.text('Trace a path'));
      await t.pump();
      await tap(t, find.text('Trace a path'));
      await tap(t, find.text('Hilltop'));
      await tap(t, find.text('Robin')); // only repeaters count
      await tap(t, find.text('Ridge'));
      expect(find.text('Hilltop, Ridge'), findsOneWidget);
      await tap(t, find.text('Trace'));
      expect(radio.sent.lastWhere((f) => f[0] == 36).sublist(10), [5, 4, 5]);
      expect(find.textContaining('back at you'), findsOneWidget);
    }));
    testWidgets('drawing a line and sending it', (t) => open(t, ground, 'map-draw', then: () async {
      radio.texts.clear();
      await tap(t, find.byTooltip('Layers'));
      await t.ensureVisible(find.text('Draw a line'));
      await t.pump();
      await tap(t, find.text('Draw a line'));
      final g = await t.startGesture(const Offset(120, 330));
      for (var i = 0; i < 20; i++) {
        await g.moveBy(Offset(8, i < 10 ? 6 : -6));
      }
      await g.up();
      await t.pump();
      await tap(t, find.text('Send'));
      await tap(t, find.text('Family'));
      expect(readLine(radio.texts.single)!.length, inInclusiveRange(3, 12));
      await t.pump(const Duration(seconds: 5)); // the word "Sent" goes away
      await t.pump(const Duration(seconds: 1));
      await tap(t, find.text('Keep'));
      expect(things.lines.length, 1);
    }));
    testWidgets('press and hold puts a pin', (t) => open(t, ground, 'map-hold', then: () async {
      await t.longPressAt(const Offset(200, 420));
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('My radio is here'), findsOneWidget);
      await tap(t, find.text('Put a pin here'));
      await t.enterText(find.byType(TextField).last, 'Truck');
      await tap(t, find.text('Save'));
      expect(things.pins.single.name, 'Truck');
    }));
    testWidgets('everything kept', (t) => open(t, const KeptScreen(), 'map-kept', ready: () => things
      ..addPin(const Pin('Camp', camp))
      ..addLine(const DrawnLine('Line', [camp, LatLng(51.03, -104.03)]))
      ..addArea(Area('Lake', camp, 2000)), then: () async {
      expect(find.text('Within 2.0 km. Everyone'), findsOneWidget);
      await tap(t, find.byTooltip('Delete').first);
      expect(things.pins, isEmpty);
    }));
    testWidgets('a new area', (t) => open(t, const NewAreaScreen(camp), 'map-area'));
    testWidgets('a pin in a message can be kept', (t) => open(t, ConversationScreen(group: radio.groups[3]), 'map-message', ready: () {
      mesh.saved.of(radio.groups[3].id).messages.add(direct(pinText('Gate', camp), 5, who: 'Robin'));
    }, then: () async {
      await tap(t, find.textContaining('Pin: Gate'));
      expect(find.text('Compass to there'), findsOneWidget);
      await tap(t, find.text('Keep the pin'));
      expect(things.pins.single.name, 'Gate');
      expect(tabNow.value, 2);
    }));
  });
  group('how far it reaches', () {
    const place = MethodChannel('hopcell/place');
    setUp(() {
      Air.instance.rested();
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.setMockMethodCallHandler(place, (c) async => c.method == 'allow' || c.method == 'watch' ? true : null);
    });
    tearDown(() {
      SignalMap.instance.end();
      mesh.saved.app.remove('mapOn');
      RangeTest.instance.stop();
      PhoneGps.instance.end();
      radio
        ..version = 5
        ..towerMap.clear()
        ..mapSays = 0
        ..loses = 0;
      for (final k in ['coverage', 'map', 'mapNew', 'mapTowers', 'mapAt', 'mapWay', 'mapTarget', 'mapShare', 'links', 'loraWas', 'hidden', 'pins']) {
        mesh.saved.app.remove(k);
      }
      radio.lora = PretendRadio.usualLora;
      forget();
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.setMockMethodCallHandler(place, null);
    });
    Future<void> tap(WidgetTester t, Finder f) async {
      await t.tap(f);
      await t.pump();
      await t.pump(const Duration(seconds: 1));
    }

    Future<void> gps(WidgetTester t, double lat, [double metres = 8]) async {
      await t.binding.defaultBinaryMessenger.handlePlatformMessage(place.name, place.codec.encodeMethodCall(MethodCall('here', {'lat': lat, 'lon': -104.03, 'metres': metres, 'minutes': 0.0})), (_) {});
      await t.pump();
    }

    /// Made-up land: this high at each place.
    Land land(LatLngBounds b, double Function(LatLng p) high) => Land([
      for (final (x, y) in Land.squares(b))
        Heights(x, y, Float32List.fromList([
          for (var j = 0; j < 256; j++)
            for (var i = 0; i < 256; i++)
              () {
                final n = 1 << Heights.zoom, lon = (x + (i + .5) / 256) / n * 360 - 180, m = pi * (1 - 2 * (y + (j + .5) / 256) / n);
                return high(LatLng(atan((exp(m) - exp(-m)) / 2) * 180 / pi, lon));
              }(),
        ])),
    ]);
    const a = LatLng(51.0, -104.1), b = LatLng(51.0, -103.957); // 10 km
    final box = LatLngBounds(const LatLng(50.8, -104.4), const LatLng(51.2, -103.6));

    test('heights come out of the picture', () {
      final p = img.Image(width: 256, height: 256)..setPixelRgb(3, 2, 130, 88, 128);
      expect(Heights.read(1, 2, img.encodePng(p))!.metres[2 * 256 + 3], closeTo(600.5, .01));
      expect(Heights.read(1, 2, img.encodePng(img.Image(width: 9, height: 9))), isNull);
      expect(Heights.read(1, 2, Uint8List.fromList([1, 2, 3])), isNull);
    });
    test('line of sight: flat land, a hill, and the curve of the earth', () {
      final flat = land(box, (_) => 500);
      expect(flat.at(a), closeTo(500, .1));
      // 10 km over flat land: the earth rises 1.5 m halfway, and the wave wants 17 m free there.
      final high = sightBetween(flat, a, 30, b, 30)!;
      expect(high.metres, closeTo(10000, 60));
      expect(high.clear, isTrue);
      expect(high.room, closeTo(28.5, .6));
      expect(high.wanted, closeTo(17.2, .6));
      final low = sightBetween(flat, a, 10, b, 10)!;
      expect((low.blocked, low.clear), (false, false));
      expect(sightBetween(flat, a, 1, b, 1)!.blocked, isTrue);
      final hill = land(box, (p) => (p.longitude + 104.03).abs() < .01 ? 560 : 500);
      expect(sightBetween(hill, a, 30, b, 30)!.blocked, isTrue);
      expect(sightBetween(hill, a, 90, b, 90)!.clear, isTrue);
      expect(sightBetween(flat, a, 30, const LatLng(51, -101), 30), isNull); // not on the phone
    });
    test('what an antenna reaches stops behind a hill', () {
      final hill = land(box, (p) => (p.longitude + 104.03).abs() < .005 ? 700 : 500), r = reachFrom((hill, a, 10, 9000, 0xFF1E7F45))!;
      final p = img.decodePng(r.png)!;
      bool seen(double lon) => p.getPixel(((lon - r.bounds.west) / (r.bounds.east - r.bounds.west) * p.width).floor(), p.height ~/ 2).a > 0;
      expect(seen(-104.07), isTrue);
      expect(seen(-104.0), isFalse);
      expect(seen(-104.2), isTrue); // the other way there is no hill
      expect(r.share, inExclusiveRange(.5, 1));
      expect(reachFrom((Land([]), a, 10, 9000, 0)), isNull);
    });
    test('heights are kept on the phone', () async {
      var asked = 0;
      final was = Terrain.client, png = img.encodePng(img.Image(width: 256, height: 256)..clear(img.ColorRgb8(129, 244, 0)));
      addTearDown(() => Terrain.client = was);
      Terrain.client = MockClient((r) async {
        asked++;
        expect(r.url.host, 's3.amazonaws.com');
        return http.Response.bytes(png, 200);
      });
      expect((await Terrain.between(a, b))!.at(a), 500);
      expect(asked, greaterThan(0));
      Terrain.client = MockClient((_) async => throw const SocketException('no internet'));
      Terrain.forget();
      expect((await Terrain.between(a, b))!.at(b), 500);
      expect(await Terrain.between(a, const LatLng(52, -103)), isNull);
      await (await Terrain.folder()).delete(recursive: true);
      Terrain.forget();
    });
    test('a square is the same here as on the towers', () {
      // The numbers of core/tests/node_tests.cpp.
      const s = Square(56700, -81273, 1 | 4, -14, [0xAB], 20833);
      expect(s.part, 11);
      expect(hex(s.bytes), '00dd7cfec287ab00000105f25161');
      expect(Square.check([s]), 0x54E2D4BE);
      expect(Square.readAll(s.bytes).single.same(s), isTrue);
      expect(Square.readAll([...s.bytes, 1, 2, 3]).length, 1);
      // HaLow has its own square in the same place.
      const h = Square(56700, -81273, 1 | 32 | Square.overHalow, -71, [0xCD], 20833);
      expect((hex(h.bytes), h.part, h.signal, s.signal), ('00dd7cfec287cd00000161b95161', s.part, -71.0, -3.5));
      expect(Square.check([h, s]), 0xA31052DE);
      expect(Square.readAll([...const Square(1, 1, Square.overHalow, 0, [], 20833).bytes, ...const Square(1, 1, 129, 0, [], 20833).bytes]), isEmpty);
      // MeshMapper's own example: 3 by 3 of ours are its square 16816_-19718.
      final o = Square.at(45.4045, -75.716, Found.heard, 1, const [1], DateTime.now());
      expect(((o.y / 3).floor(), (o.x / 3).floor()), (16816, -19718));
      // In any order the same, and a new season starts again.
      const a = Square(1, 1, 1, 40, [7], 90 * 200), b = Square(1, 1, 32, Square.noSignal, [], 90 * 200 + 5), c = Square(1, 1, 32, Square.noSignal, [], 90 * 201);
      expect(a.merge(b).same(b.merge(a)), isTrue);
      expect((a.merge(b).main, a.merge(b).signal, a.merge(b).day), (Found.twoWay, 10.0, 18005));
      expect(a.merge(c).same(c) && c.merge(a).same(c), isTrue);
    });
    test('the lock of a channel message', () async {
      // The example of the AES standard, FIPS 197.
      expect(hex(await Air.oneBlock(unhex('000102030405060708090a0b0c0d0e0f'), unhex('00112233445566778899aabbccddeeff'))), '69c4e0d86a7b0430d8cdb78070b4c55a');
    });
    testWidgets('the signal map records what it hears', (t) async {
      PhoneGps.instance.start();
      await connect(t);
      final m = SignalMap.instance..way = MapWay.listen;
      void hear(int snr, {int rssi = -96, int first = 0x15}) => radio.say([0x88, snr * 4 & 255, rssi & 255, first, 2, 0x11, 4, 1, 2, 3]);
      hear(9);
      expect(await m.start(), isTrue);
      hear(9);
      expect(m.mine, isEmpty); // no place yet
      await gps(t, 51.0201);
      hear(3);
      hear(7);
      hear(5);
      hear(12, rssi: -20); // a repeater in the same car
      hear(12, first: 0x09); // a private message: not one of the two types that count
      expect([for (final s in m.mine) (s.signal, hex(s.who), s.main)], [(7.0, '04', Found.heard)]);
      expect(m.at(const LatLng(51.0201, -104.03)), isNotNull);
      await gps(t, 51.05, 400); // too rough
      hear(9);
      await gps(t, 51.03);
      radio.say([0x88, 40, 0xC0, 0x15, 0, 1, 2, 3]); // someone's own radio, not a repeater
      expect(m.mine.length, 1);
      hear(-4);
      expect(m.mine.length, 2);
      m.stop();
      await gps(t, 51.06);
      hear(9);
      expect(m.mine.length, 2);
      m.clear();
      expect(m.mine, isEmpty);
      await leave(t);
    });
    testWidgets('the signal map is one switch, and stays on', (t) async {
      final m = SignalMap.instance;
      PhoneGps.instance.start();
      m.begin();
      await connect(t);
      radio.status(tower: false);
      await t.pumpWidget(app(shell(4)));
      await t.pump(const Duration(seconds: 1));
      expect((m.wanted, m.isOn), (false, false)); // never without being asked
      final tile = find.widgetWithText(SwitchListTile, 'Signal map');
      Future<void> press() async {
        final page = find.byType(Scrollable).last;
        t.state<ScrollableState>(page).position.jumpTo(0);
        await t.pump();
        await t.scrollUntilVisible(tile, 200, scrollable: page);
        await t.ensureVisible(tile);
        await t.pump(const Duration(seconds: 1));
        await tap(t, tile);
      }

      await press();
      await t.pump(const Duration(seconds: 1));
      expect((m.wanted, m.isOn, m.state), (true, true, 'On. It waits for your location'));
      await gps(t, 51.02);
      expect(m.state, 'On. It records LoRa and HaLow');
      // One recording for both.
      radio.say([0xDB, 0, 1, 1, 3, -71 & 255, 7, 7, 7]);
      radio.say([0x88, 28, -96 & 255, 0x15, 2, 0x11, 4, 1, 2, 3]);
      expect({for (final s in m.mine) s.halow}, {true, false});
      // The app is closed and opened: nobody has to start it.
      m.stop();
      expect(m.isOn, isFalse);
      radio.status(tower: false);
      await t.pump(const Duration(seconds: 1));
      expect(m.isOn, isTrue);
      // In one place the GPS is asked less often, and at once more often after moving.
      final now = DateTime.now();
      await gps(t, 51.03);
      m.rest(now);
      m.rest(now.add(const Duration(minutes: 6)));
      expect(m.pace, 30);
      await gps(t, 51.04);
      m.rest(now.add(const Duration(minutes: 7)));
      expect(m.pace, 5);
      // Without a radio it waits, and goes on when the radio is back.
      await mesh.disconnect();
      await t.pump(const Duration(seconds: 1));
      m.rest(now.add(const Duration(minutes: 8)));
      expect(m.isOn, isTrue);
      m.rest(now.add(const Duration(minutes: 19)));
      expect((m.wanted, m.isOn, m.state), (true, false, 'On. It waits for your radio'));
      await connect(t);
      expect(m.isOn, isTrue);
      await press();
      await t.pump(const Duration(seconds: 1));
      radio.status(tower: false);
      await t.pump(const Duration(seconds: 1));
      expect((m.wanted, m.isOn), (false, false));
      m.clear();
      m.end();
      await leave(t);
    });
    testWidgets('the signal map with LoRa only: no tower, and it stays on the phone', (t) async {
      radio.hopcell = false;
      addTearDown(() => radio.hopcell = true);
      final m = SignalMap.instance;
      PhoneGps.instance.start();
      m.begin();
      await connect(t);
      expect(await m.turn(on: true), isTrue);
      m.way = MapWay.listen;
      await gps(t, 51.02);
      expect(m.state, 'On. It records LoRa');
      radio.say([0x88, 28, -96 & 255, 0x15, 2, 0x11, 4, 1, 2, 3]);
      expect((m.mine.single.main, m.mine.single.halow), (Found.heard, false));
      expect(m.at(const LatLng(51.02, -104.03)), isNotNull); // on the map, without any tower
      expect(m.whyNot, startsWith('No tower is needed'));
      expect(radio.sent.where((f) => f[0] == 0xE7), isEmpty);
      await m.turn(on: false);
      m.clear();
      m.end();
      await leave(t);
    });
    testWidgets('phones get the map of the towers by themselves', (t) async {
      final m = SignalMap.instance;
      m.begin();
      await connect(t);
      radio.version = 8;
      for (var i = 0; i < 20; i++) {
        final s = Square(56100 + i, -80000, Found.twoWay.bit, 30, const [9], dayOf(DateTime.now()));
        radio.towerMap[s.key] = s;
      }
      radio.status(tower: false, connected: false);
      await t.pump(const Duration(seconds: 2));
      expect(m.towers, isEmpty); // no tower in range
      radio.status(tower: false);
      for (var i = 0; i < 12; i++) {
        await t.pump(const Duration(milliseconds: 100));
      }
      expect((m.wanted, m.isOn, m.towers.length), (false, false, 20)); // it records nothing, and has the map
      // Not again with every word from the radio.
      radio.sent.clear();
      radio.status(tower: false);
      await t.pump(const Duration(seconds: 1));
      expect(radio.sent.where((f) => f[0] == 0xE7), isEmpty);
      m.end();
      await leave(t);
    });
    testWidgets('the signal map records HaLow beside LoRa', (t) async {
      PhoneGps.instance.start();
      await connect(t);
      final m = SignalMap.instance..way = MapWay.listen;
      // registration, key, method, bars, dBm, and the start of the tower's key
      void says(int registration, int dBm, {bool key = true, int method = 1}) => radio.say([0xDB, registration, key ? 1 : 0, method, 3, dBm & 255, ...registration == 0 ? [7, 7, 7] : [0, 0, 0]]);
      Square? here(double lat, {bool halow = true}) => m.at(LatLng(lat, -104.03), halow: halow);
      radio.status(tower: false);
      expect(await m.start(), isTrue);
      await gps(t, 51.02);
      says(0, -80);
      says(0, -71);
      says(0, -75);
      radio.say([0x88, 28, -96 & 255, 0x15, 2, 0x11, 4, 1, 2, 3]);
      expect((here(51.02)!.signal, hex(here(51.02)!.who), here(51.02)!.main), (-71.0, '070707', Found.twoWay));
      expect((here(51.02, halow: false)!.signal, here(51.02, halow: false)!.main), (7.0, Found.heard));
      expect(m.mine.length, 2);
      await gps(t, 51.03);
      says(0, 0); // connected, the strength isn't known yet
      expect((here(51.03)!.signal, here(51.03)!.main), (null, Found.twoWay));
      await gps(t, 51.04);
      says(0, -20); // a tower in the same car
      expect(here(51.04), isNull);
      // These say nothing about the place: no key, banned, and one that has only just lost its tower.
      says(5, 0, key: false);
      says(7, 0);
      radio.status(tower: false, connected: false);
      says(5, 0, method: 2);
      expect(here(51.04), isNull);
      m.noTowerFor(SignalMap.givesUp);
      says(5, 0, method: 2);
      expect((here(51.04)!.main, here(51.04, halow: false)), (Found.dropped, null));
      m.stop();
      await leave(t);
    });
    testWidgets('the signal map asks and sends in turn, once in each place', (t) async {
      PhoneGps.instance.start();
      await connect(t);
      final m = SignalMap.instance..way = MapWay.hybrid;
      radio.texts.clear();
      radio.sent.clear();
      expect(await m.start(), isTrue);
      var clock = DateTime.now();
      Future<void> next({List<int>? echo}) async {
        Air.instance.rested();
        clock = clock.add(const Duration(seconds: 31));
        unawaited(m.look(clock));
        for (var i = 0; i < 5; i++) {
          await t.runAsync(() => Future<void>.delayed(const Duration(milliseconds: 5)));
          await t.pump();
        }
        if (echo != null) {
          final c = mesh.channels.firstWhere((c) => c.name == SignalMap.channel);
          final start = (await t.runAsync(() => Air.firstBlock(c.secret, clock.millisecondsSinceEpoch ~/ 1000, '${mesh.myName}: ${radio.texts.last}')))!;
          radio.say([0x88, 24, 0xA6, 0x15, 2, ...echo, 9, 9, 9, ...start, 1, 2, 3]);
          radio.say([0x88, 60, 0xA6, 0x15, 2, 0x11, 0x22, 9, 9, 9, ...start.reversed, 1, 2, 3]); // someone else's
        }
        await t.pump(const Duration(seconds: 9));
        await t.pump();
      }

      await gps(t, 51.02);
      await next(echo: [0x11, 0x05]);
      expect(radio.texts.length, 1);
      expect(radio.texts.single, startsWith('HC '));
      final first = m.at(const LatLng(51.02, -104.03))!;
      expect((first.main, first.kinds & Found.dropped.bit), (Found.twoWay, 0));
      expect(m.said, '1 repeater passed the message on.');
      await next(); // not moved
      expect(radio.sent.where((f) => f[0] == 55), isEmpty);
      await gps(t, 51.03);
      await next();
      expect(radio.sent.where((f) => f[0] == 55).length, 1);
      expect(m.at(const LatLng(51.03, -104.03))!.main, Found.answered);
      await gps(t, 51.04);
      await next(); // a message again, and nobody passes it on
      expect(radio.texts.length, 2);
      expect((m.at(const LatLng(51.04, -104.03))!.main, m.said), (Found.dropped, 'No repeater passed the message on.'));
      // Where it is green already, no message goes out.
      await gps(t, 51.05);
      await next();
      await gps(t, 51.02);
      await next();
      expect(radio.texts.length, 2);
      m.way = MapWay.messages;
      await gps(t, 51.03);
      await next();
      expect(radio.texts.length, 3);
      await gps(t, 51.02);
      await next();
      expect((radio.texts.length, m.said), (3, 'This square is known already. It waits for the next one.'));
      m
        ..target = mesh.contacts.firstWhere((c) => c.name == 'Hilltop')
        ..way = MapWay.trace;
      await gps(t, 51.07);
      await next();
      expect((m.at(const LatLng(51.07, -104.03))!.main, m.said), (Found.answered, 'Hilltop answered.'));
      expect(mesh.channels.any((c) => c.name == SignalMap.channel), isTrue);
      m.stop();
      await t.pump(const Duration(seconds: 1));
      expect(mesh.channels.any((c) => c.name == SignalMap.channel), isFalse);
      await leave(t);
    });
    testWidgets('the signal map goes to the tower and back', (t) async {
      await connect(t);
      radio
        ..version = 7
        ..status(tower: false);
      final m = SignalMap.instance, now = DateTime.now();
      Future<void> sync() async {
        unawaited(m.sync());
        for (var i = 0; i < 12; i++) {
          await t.pump(const Duration(milliseconds: 100));
        }
      }

      for (var i = 0; i < 30; i++) {
        m.add(Place(51 + i * .002, -104, 5, 0), Found.answered, 4, [5], now);
      }
      await sync();
      expect((m.problem, m.waiting), ('Update your radio\'s firmware to share the map.', 30));
      radio
        ..version = 8
        ..status(tower: false);
      // Others have been elsewhere, many of them in one part.
      for (var i = 0; i < 40; i++) {
        final s = Square(56000, -80000 + 16 * i, Found.twoWay.bit, 30, const [9], dayOf(now));
        radio.towerMap[s.key] = s;
      }
      radio.loses = 1; // it notices, and asks again
      await sync();
      expect((m.problem, m.waiting, radio.towerMap.length, m.towers.length), ('', 0, 70, 70));
      expect(m.mine.length, 30);
      // Nothing new: no squares travel.
      radio.sent.clear();
      await sync();
      expect(radio.sent.where((f) => f[0] == 0xE7).length, 16);
      // What is recorded while it isn't shared never leaves the phone.
      m.share = false;
      m.add(const Place(52, -104, 5, 0), Found.heard, 4, [5], now);
      m.share = true;
      await sync();
      expect((radio.towerMap.length, m.mine.length), (70, 31));
      radio.mapSays = 1;
      m.add(const Place(53, -104, 5, 0), Found.heard, 4, [5], now);
      await sync();
      expect((m.problem, m.waiting), ('The owner of this tower doesn\'t keep the map on it.', 1));
      await leave(t);
    });
    test('the old record stays, and stays on the phone', () {
      mesh.saved.app['coverage'] = <String, dynamic>{'51020 -72821': [7.0, 1798000000], '51030 -72821': [null, 1798000000]};
      expect([for (final s in SignalMap.instance.mine) (s.signal, s.main)], [(7.0, Found.heard)]);
      expect((SignalMap.instance.waiting, mesh.saved.app.containsKey('coverage')), (0, false));
    });
    testWidgets('the range test asks once a minute and stops by itself', (t) async {
      PhoneGps.instance.start();
      await connect(t);
      final test = RangeTest.instance, start = DateTime.now();
      radio.sent.clear();
      Iterable<List<int>> traces() => radio.sent.where((f) => f[0] == 36);
      expect(await test.start(radio.people[4]), isTrue);
      await gps(t, 51.02);
      await t.pump(const Duration(seconds: 1));
      expect(traces().length, 1);
      await test.look(start.add(const Duration(seconds: 30)));
      expect(traces().length, 1);
      radio.far = false;
      Air.instance.rested();
      unawaited(test.look(start.add(const Duration(minutes: 2))));
      await t.pump(const Duration(seconds: 10));
      radio.far = true;
      expect(traces().length, 2);
      expect([for (final x in test.tries) x.snr == null], [true, false]);
      for (var i = 3; i < 80; i++) {
        Air.instance.rested();
        await test.look(start.add(Duration(minutes: i)));
      }
      expect(traces().length, RangeTest.most);
      expect(test.isOn, isFalse);
      expect(test.best, closeTo(5400, 200));
      await leave(t);
    });
    testWidgets('the LoRa scan listens on each setting and puts mine back', (t) async {
      await connect(t);
      final scan = LoraScan.instance, was = LoraScan.each;
      LoraScan.each = const Duration(seconds: 2);
      addTearDown(() => LoraScan.each = was);
      radio.lora = [...le32(910525), ...le32(62500), 8, 5];
      await mesh.disconnect();
      await connect(t);
      radio.sent.clear();
      unawaited(scan.scan());
      for (var i = 0; i < 20 && scan.now == null; i++) {
        await t.pump(const Duration(milliseconds: 200)); // it saves my settings first
      }
      await t.pump(const Duration(milliseconds: 500));
      radio.say([0x88, 26, 0xA6, 4 << 2 | 1, 0, 1, 2, 3]);
      await t.pump(const Duration(seconds: 2));
      expect(scan.now!.spreading, 7);
      radio.say([0x88, 26, 0xA6, 4 << 2 | 1, 0, 1, 2, 3]);
      radio.say([0x88, 26, 0xA6, 4 << 2 | 1, 0, 1, 2, 3]);
      await t.pump(const Duration(seconds: 20));
      await t.pump(const Duration(seconds: 1));
      expect(scan.now, isNull);
      expect(scan.heard.values, [1, 2, 0, 0]);
      expect(radio.lora, [...le32(910525), ...le32(62500), 8, 5]);
      expect(mesh.saved.app['loraWas'], isNull);
      // The phone died in the middle of a scan.
      radio.lora = [...le32(910525), ...le32(250000), 11, 5];
      await mesh.disconnect();
      mesh.saved.app['loraWas'] = {'key': hex(key(99)), 'khz': 910525, 'hz': 62500, 'sf': 8, 'cr': 5};
      scan.start();
      await connect(t);
      await t.pump(const Duration(seconds: 2));
      expect(radio.lora, [...le32(910525), ...le32(62500), 8, 5]);
      expect(mesh.saved.app['loraWas'], isNull);
      await leave(t);
    });
    testWidgets('who hears whom, from the routes of packets', (t) async {
      await connect(t);
      Links.instance.start();
      radio.say([0x88, 26, 0xA6, 5 << 2 | 1, 2, 5, 4, 1, 2, 3]);
      radio.say([0x88, 26, 0xA6, 5 << 2 | 1, 3, 4, 5, 0x33, 1, 2, 3]); // 33 is nobody that is known
      radio.say([0x88, 26, 0xA6, 5 << 2 | 2, 2, 5, 6, 1, 2, 3]); // a way still to go says nothing
      expect([for (final (a, b) in Links.instance.known) '${a.name} ${b.name}'], ['Ridge Hilltop']);
      Links.instance.add(['05', '06'], DateTime.now().add(const Duration(days: 8)));
      expect(Links.instance.known.length, 1); // the old ones are gone
      await leave(t);
    });
    testWidgets('the regions of a repeater', (t) async {
      await connect(t);
      expect(await Air.instance.regions(radio.people[4]), ['*', 'lakes', 'north']);
      expect(radio.sent.last, [57, ...key(5), 1, 0]);
      Air.instance.rested();
      final far = Contact(key: key(5), name: 'Hilltop', kind: Kind.repeater, routeLength: 3, route: Uint8List.fromList([1, 2, 3, ...List.filled(61, 0)]));
      await Air.instance.regions(far);
      expect(radio.sent.last.sublist(33), [1, 3, 3, 2, 1]);
      Air.instance.rested();
      await expectLater(Air.instance.regions(far.but(routeLength: Contact.noRoute)), throwsA(isA<NoRoute>()));
      await leave(t);
    });
    testWidgets('a backup has everything but secrets, and brings it back', (t) async {
      radio.hopcell = false;
      radio.protocol = 14;
      addTearDown(() {
        radio.hopcell = true;
        radio.protocol = 10;
      });
      await connect(t);
      mesh.saved.app['pins'] = [{'name': 'Camp', 'lat': 51.02, 'lon': -104.03}];
      late Backup b;
      unawaited(Backup.make().then((x) => b = x));
      await t.pump(const Duration(seconds: 20));
      final s = b.text;
      expect(s, contains(hex(radio.groups[3].secret)));
      expect((b.radio!['knobs'] as Map).keys, isNot(contains('pin')));
      expect(b.radio!['sf'], 7);
      final back = Backup.read(s)!;
      expect(back.text, s);
      for (final bad in ['', '{}', '[1]', s.substring(0, s.length ~/ 2), s.replaceFirst('"khz"', '"kHz"')]) {
        expect(Backup.read(bad), isNull);
      }
      expect(Backup.read(s.replaceFirst('"app": {', '"app": {"notify": 5, "stay": true,'))!.app.keys, isNot(anyElement(isIn(['notify', 'stay']))));
      // Into a radio that has some of it already.
      radio.sent.clear();
      back.putApp();
      expect((mesh.saved.app['pins'] as List).length, 1);
      final more = Backup(b.made, b.app, [...b.contacts, person(44, 'New one')], [...b.channels, ('Camp', List.filled(16, 9))], {...b.radio!, 'sf': 8, 'name': 'Pocket'});
      expect(await more.putPeople(), (2, 0));
      expect(radio.sent.where((f) => f[0] == 9).length, 1);
      late List<String> no;
      unawaited(more.putRadio().then((x) => no = x));
      await t.pump(const Duration(seconds: 20));
      expect(no, isEmpty);
      expect(radio.lora[8], 8);
      expect(radio.name, 'Pocket');
      radio.name = 'Jordan';
      await leave(t);
    });
    testWidgets('the backup page', (t) => open(t, BackupScreen(found: Backup(now, const {}, [person(1, 'Robin')], const [], const {'name': 'Jordan', 'khz': 910525, 'hz': 62500, 'sf': 7, 'cr': 5, 'power': 20, 'knobs': <String, dynamic>{}})), 'reach-backup'));
    for (final dark in [false, true]) {
      testWidgets('the signal map page${dark ? ', at night' : ''}', (t) => open(t, const SignalMapScreen(), 'reach-coverage${dark ? '-night' : ''}', dark: dark, ready: () {
        radio.version = 8;
        radio.status(tower: false);
        for (var i = 0; i < 9; i++) {
          SignalMap.instance.add(Place(51.0 + i * .002, -104.06, 5, 0), Found.twoWay, 5, [4], DateTime.now());
          if (i < 4) SignalMap.instance.add(Place(51.0 + i * .002, -104.06, 5, 0), Found.twoWay, -70, [7, 7, 7], DateTime.now(), halow: true);
        }
      }, then: () async {
        await tap(t, find.byTooltip('Update now'));
        expect(find.text('From the towers: 9 LoRa and 4 HaLow squares'), findsOneWidget);
        expect(radio.towerMap.length, 13);
        await tap(t, find.text('How it tests LoRa'));
        await t.pump(const Duration(seconds: 1));
        await tap(t, find.text('Questions'));
        await t.pump(const Duration(seconds: 1));
        expect(SignalMap.instance.way, MapWay.questions);
      }));
    }
    testWidgets('the LoRa scan page', (t) => open(t, const LoraScanScreen(), 'reach-scan'));
    testWidgets('the range page', (t) => open(t, const RangeScreen(), 'reach-range', then: () async {
      await tap(t, find.text('Start'));
      expect(find.text('Hilltop'), findsOneWidget);
      expect(find.text('Robin'), findsNothing);
      await tap(t, find.text('Hilltop'));
      await t.pump(const Duration(seconds: 2));
      expect(find.text('Testing with Hilltop'), findsOneWidget);
      await tap(t, find.text('Stop'));
    }));
    testWidgets('coverage and links on the map', (t) => open(t, const Scaffold(body: MapTab(ground: SizedBox.expand())), 'reach-map', ready: () {
      MapThings.instance
        ..show('lora', yes: true)
        ..show('links', yes: true);
      Links.instance.add(['05', '04'], DateTime.now());
      // A drive: green near the repeaters, then answers only, then nothing.
      for (var i = 0; i < 160; i++) {
        final what = i < 60 ? Found.twoWay : i < 90 ? Found.answered : i < 130 ? Found.heard : Found.dropped;
        SignalMap.instance.add(Place(51.0 + i * .0006 + sin(i / 9) * .004, -104.08 + i * .0011, 5, 0), what, what == Found.dropped ? null : 11 - i * .1, [4], DateTime.now());
      }
    }, then: () async {
      await t.longPressAt(const Offset(200, 420));
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      await tap(t, find.text('What an antenna here could reach'));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('Antenna 6 m above the ground'), findsOneWidget);
      t.state<NavigatorState>(find.byType(Navigator).first).pop();
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
    }));
    testWidgets('HaLow on the map, and what is known about one place', (t) => open(t, const Scaffold(body: MapTab(ground: SizedBox.expand())), 'reach-halow', ready: () {
      MapThings.instance.show('lora', yes: true);
      radio.status(tower: false);
      for (var i = 0; i < 160; i++) {
        final p = Place(51.0 + i * .0006 + sin(i / 9) * .004, -104.08 + i * .0011, 5, 0), near = i > 30 && i < 95;
        SignalMap.instance
          ..add(p, Found.twoWay, 11 - i * .1, [4], DateTime.now())
          ..add(p, near ? Found.twoWay : Found.dropped, near ? -60.0 - (i - 62).abs() : null, [7, 7, 7], DateTime.now(), halow: true);
      }
    }, then: () async {
      // They are layers in the Layers menu, and nothing is on the map itself.
      final things = MapThings.instance, lora = find.widgetWithText(SwitchListTile, 'LoRa signal'), halow = find.widgetWithText(SwitchListTile, 'HaLow signal'), own = find.widgetWithText(SwitchListTile, 'Only what I recorded');
      Iterable<SignalLayer> drawn() => t.widgetList<SignalLayer>(find.byType(SignalLayer));
      expect(find.byType(FilterChip), findsNothing);
      expect(drawn().map((x) => (x.halow, x.half, x.onlyMine)), [(false, false, false)]);
      await tap(t, find.byTooltip('Layers'));
      await tap(t, lora); // it was on
      expect(drawn(), isEmpty);
      expect(own, findsNothing);
      await tap(t, halow);
      expect(drawn().map((x) => (x.halow, x.half, x.onlyMine)), [(true, false, false)]);
      await tap(t, own);
      expect(drawn().single.onlyMine, isTrue);
      await tap(t, lora);
      expect(drawn().map((x) => (x.halow, x.half, x.onlyMine)), [(false, true, true), (true, true, true)]);
      expect(find.text('The left half of each square'), findsOneWidget);
      await tap(t, own);
      // Each has its own half of a square, and the map is seen through both.
      final left = SignalMap.instance.shapes(1, halow: false, onlyMine: false, half: true).first, right = SignalMap.instance.shapes(1, halow: true, onlyMine: false, half: true).first;
      expect(left.color!.a, lessThan(.5));
      expect(left.points.map((p) => p.longitude).reduce(max), closeTo(right.points.map((p) => p.longitude).reduce(min), 1e-9));
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/map-signal-layers.png'));
      t.state<NavigatorState>(find.byType(Navigator).first).pop();
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      expect(things.shows('lora') && things.shows('halow') && !things.shows('only mine'), isTrue);
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/reach-halow-layers.png'));
      final c = t.element(find.byType(MapTab)), m = SignalMap.instance, both = m.mine.where((s) => s.halow && s.signal != null).first;
      squareSheet(c, [m.mine.firstWhere((s) => !s.halow && s.y == both.y && s.x == both.x), both]);
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('LoRa here'), findsOneWidget);
      expect(find.text('HaLow here'), findsOneWidget);
      expect(find.text('Connected'), findsOneWidget);
      expect(find.textContaining('dBm'), findsOneWidget);
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/reach-place.png'));
      t.state<NavigatorState>(find.byType(Navigator).first).pop();
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
    }));
    testWidgets('the line of sight page', (t) async {
      final was = Terrain.client;
      addTearDown(() => Terrain.client = was);
      await t.runAsync(() async {
        final rough = land(LatLngBounds.fromPoints([a, b]), (p) => 520 + 22 * sin(p.longitude * 190) + 12 * sin(p.longitude * 610)), squares = Land.squares(LatLngBounds.fromPoints([a, b]));
        final pngs = <String, Uint8List>{};
        for (final (x, y) in squares) {
          final p = img.Image(width: 256, height: 256), n = 1 << Heights.zoom;
          for (final c in p) {
            final h = rough.at(LatLng(51, ((x + (c.x + .5) / 256) / n * 360 - 180).clamp(-104.1, -103.957))) + 32768;
            c.setRgb(h ~/ 256, (h % 256).floor(), (h * 256 % 256).floor());
          }
          pngs['$x/$y.png'] = img.encodePng(p);
        }
        Terrain.client = MockClient((r) async => http.Response.bytes(pngs.entries.firstWhere((e) => r.url.path.endsWith(e.key)).value, 200));
        await Terrain.between(a, b);
      });
      await open(t, const SightScreen('Hilltop', a, 'Ridge', b), 'reach-sight', then: () async {
        await t.runAsync(() => Future<void>.delayed(const Duration(milliseconds: 200)));
        await t.pump(const Duration(seconds: 1));
        expect(find.text('Hilltop to Ridge, 10 km'), findsOneWidget);
        expect(find.byType(Slider), findsNWidgets(2));
      });
      Terrain.forget();
    });
  });
  group('staying safe', () {
    const place = MethodChannel('hopcell/place');
    setUp(() => TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.setMockMethodCallHandler(place, (c) async => c.method == 'allow' || c.method == 'watch' ? true : null));
    tearDown(() {
      PhoneGps.instance.end();
      mesh.saved.app
        ..remove('sos')
        ..remove('checkIns');
      forget();
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.setMockMethodCallHandler(place, null);
    });
    Future<void> gps(WidgetTester t, double lat) async {
      await t.binding.defaultBinaryMessenger.handlePlatformMessage(place.name, place.codec.encodeMethodCall(MethodCall('here', {'lat': lat, 'lon': -104.03, 'metres': 8.0, 'minutes': 0.0})), (_) {});
      await t.pump();
    }

    testWidgets('an SOS says where I am every 5 minutes, until I am safe', (t) async {
      final sos = SosFollow.instance, start = DateTime.now(), id = radio.groups[3].id;
      PhoneGps.instance.start();
      await connect(t);
      radio.status(tower: false);
      radio.texts.clear();
      await sos.begin([id]);
      await gps(t, 51.02);
      await sos.look(start.add(const Duration(minutes: 2)));
      expect(radio.texts, isEmpty);
      await sos.look(start.add(const Duration(minutes: 6)));
      await sos.look(start.add(const Duration(minutes: 7)));
      expect(radio.texts, ['SOS update. I am at 51.02000, -104.03000, within 8 m. Last GPS lock: under 1 min ago.']);
      expect(isSos(radio.texts.single), isFalse); // only the first one rings
      await sos.look(start.add(const Duration(minutes: 12)));
      expect(radio.texts.length, 2);
      expect(mesh.saved.of(id).messages.length, 1);
      expect(mesh.saved.app['sos'], isNotNull); // it goes on when the app is opened again
      await t.pumpWidget(app(ConversationScreen(group: radio.groups[3])));
      await t.pump(const Duration(seconds: 1));
      await t.tap(find.text('I am safe: end the SOS'));
      await t.pump(const Duration(seconds: 1));
      await t.tap(find.text('I am safe'));
      await t.pump(const Duration(seconds: 1));
      expect(radio.texts.last, 'SOS cancelled. I am safe.');
      expect(sos.isOn, isFalse);
      await leave(t);
    });
    testWidgets('an SOS ends even if one of its channels was left', (t) async {
      final sos = SosFollow.instance;
      await connect(t);
      radio.texts.clear();
      await sos.begin(['c${'9f' * 16}', radio.groups[3].id]);
      expect(await sos.cancel(), isTrue);
      expect(sos.isOn, isFalse);
      expect(radio.texts, ['SOS cancelled. I am safe.']);
      await leave(t);
    });
    testWidgets('an SOS that cannot be cancelled yet stays on', (t) async {
      final sos = SosFollow.instance;
      await connect(t);
      await sos.begin([radio.groups[3].id]);
      await mesh.disconnect();
      expect(await sos.cancel(), isFalse);
      expect(sos.isOn, isTrue);
      await connect(t);
      expect(await sos.cancel(), isTrue);
      expect(sos.isOn, isFalse);
      await leave(t);
    });
    test('someone who does not check in sets off one alarm', () {
      final checks = CheckIns.instance, told = <String>[], id = radio.groups[3].id, start = DateTime(2026, 5, 1, 12), was = checks.onNews;
      checks.onNews = (_, title, _, {required alarm}) => told.add('$alarm $title');
      addTearDown(() => checks.onNews = was);
      void say(String who, String s, int minute, {bool mine = false}) => mesh.saved.of(id).messages.add(Message(mine: mine, who: who, text: s, at: start.add(Duration(minutes: minute)), stamp: minute));
      void look(int minute) => checks.look(start.add(Duration(minutes: minute)));
      say('Robin', checkInText(const Duration(minutes: 60)), 0);
      say('Sam Field', checkInText(const Duration(minutes: 60)), 1);
      say('Jordan', checkInText(const Duration(minutes: 120)), 2, mine: true);
      say('Sam Field', okText(null), 50);
      look(65);
      expect(told, isEmpty);
      look(71);
      look(90);
      expect(told, ['true Robin did not check in']);
      look(113);
      look(140);
      expect(told, ['true Robin did not check in', 'false Time to check in']);
      say('Robin', 'I\'m OK. Long walk', 150);
      expect([for (final c in checks.open(at: start.add(const Duration(minutes: 150)))) c.said.who], ['Jordan']);
      say('Max', checkInText(const Duration(minutes: 60)), 151);
      for (var i = 0; i < 900; i++) {
        say('Sam Field', 'Busy here $i', 152);
      }
      look(230);
      expect(told.last, 'true Max did not check in');
      told.removeLast();
      say('Alex', checkInText(const Duration(minutes: 60)), 160);
      look(160 + 60 + 24 * 60 + 5); // the phone was off all day
      expect(told.length, 2);
    });
    test('a shared list is the same for everyone', () {
      var n = 0;
      Message m(String s) => Message(mine: false, who: 'Robin', text: s, at: now, stamp: ++n);
      final all = [m('List Supplies: + tent, stove, Rope'), m('List supplies: done STOVE'), m('List Supplies: + tent, map'), m('List Supplies: remove rope'), m('List Other: done tent'), m('List for tomorrow'), m('List Supplies: done map'), m('List Supplies: not done map')];
      for (final x in [all, all.reversed]) {
        final list = listsIn(x).single;
        expect(list.name, 'Supplies');
        expect(list.items, {'tent': false, 'stove': true, 'map': false});
      }
      final many = [for (var i = 0; i < 30; i++) 'thing number $i'], texts = addTexts('Big', many, 133);
      expect(texts.every((s) => bytesOf(s) <= 133), isTrue);
      expect(listsIn([for (final s in texts) m(s)]).single.items.keys, many);
    });
    testWidgets('the lists', (t) => open(t, ListsScreen(group: radio.groups[3]), 'safe-lists', ready: () {
      mesh.saved.of(radio.groups[3].id).messages.addAll([for (final (i, s) in ['List Supplies: + Tent, Stove, Rope', 'List Supplies: done Stove'].indexed) Message(mine: false, who: 'Robin', text: s, at: ago(9), stamp: i)]);
    }, then: () async {
      radio.texts.clear();
      expect(find.text('Supplies, 1 of 3 done'), findsOneWidget);
      await t.tap(find.text('Tent'));
      await t.pump(const Duration(seconds: 1));
      expect(radio.texts, ['List Supplies: done Tent']);
    }));
    testWidgets('checking in', (t) => open(t, ConversationScreen(group: radio.groups[3]), 'safe-checkin', ready: () {
      mesh.saved.of(radio.groups[3].id).messages.add(Message(mine: true, who: 'Jordan', text: checkInText(const Duration(minutes: 60)), at: now, stamp: 1, state: Sent.sent));
    }, then: () async {
      radio.texts.clear();
      expect(find.textContaining('Check in by'), findsOneWidget);
      await t.tap(find.text('I\'m OK'));
      await t.pump(const Duration(seconds: 2));
      expect(radio.texts.single, startsWith('I\'m OK.'));
      expect(find.textContaining('Check in by'), findsNothing);
    }));
  });
  testWidgets('the tabs stay below every screen', (t) async {
    talked();
    await connect(t);
    radio.status(tower: false);
    await t.pumpWidget(app(shell(0)));
    await t.pump(const Duration(seconds: 1));
    Finder tab(String name) => find.descendant(of: find.byType(HopNav), matching: find.text(name)).hitTestable();
    Future<void> tap(Finder f) async {
      await t.tap(f);
      await t.pump();
      await t.pump(const Duration(seconds: 1));
    }

    await tap(find.text('Robin'));
    expect(find.byType(ConversationScreen), findsOneWidget);
    expect(tab('Channels'), findsOneWidget);
    expect(t.getBottomLeft(find.byType(TextField)).dy, lessThan(t.getTopLeft(find.byType(HopNav)).dy));
    await tap(tab('Channels'));
    expect(find.byType(ConversationScreen), findsNothing);
    await tap(find.text('Family'));
    expect(tab('Contacts'), findsOneWidget);
    await tap(find.byTooltip('More')); // even with a sheet open
    await tap(tab('Settings'));
    expect(find.text('Leave'), findsNothing);
    await t.scrollUntilVisible(find.text('Notifications'), 200, scrollable: find.byType(Scrollable).last);
    await t.ensureVisible(find.text('Notifications')); // not half behind the tabs
    await t.pump(const Duration(seconds: 1));
    await tap(find.text('Notifications'));
    expect(find.byType(NoticesScreen), findsOneWidget);
    expect(tab('Map'), findsOneWidget);
    await tap(tab('Contacts'));
    expect(find.text('Robin').hitTestable(), findsOneWidget);
    await leave(t);
    forget();
  });

  group('emergency', () {
    Future<void> hold(WidgetTester t, Channel c) async {
      t.view.physicalSize = const Size(1080, 2400);
      t.view.devicePixelRatio = 2.6;
      addTearDown(t.view.reset);
      await t.pumpWidget(app(ConversationScreen(key: ValueKey(c.id), group: c)));
      await t.pump(const Duration(seconds: 1));
      radio.texts.clear();
      radio.sent.clear();
      final g = await t.startGesture(t.getCenter(find.descendant(of: find.byType(EmergencyButton), matching: find.textContaining('hold 3')).last));
      for (var i = 0; i < 40; i++) {
        await t.pump(const Duration(milliseconds: 100));
      }
      await g.up();
      await t.pump(const Duration(seconds: 1));
    }

    // Where the phone says it is: at once, or after looking.
    Map<String, double>? known, found;
    setUp(() {
      known = found = null;
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.setMockMethodCallHandler(const MethodChannel('hopcell/place'), (c) async => c.method == 'known' ? known : found);
    });
    const spot = {'lat': 51.02, 'lon': -104.03, 'metres': 11.2, 'minutes': 0.4};

    List<int> numbers() => [for (final f in radio.sent) if (f[0] == 3) f[2]];
    bool called() => radio.sent.any((f) => f[0] == 0xC1 && utf8.decode(f.sublist(1)).startsWith('emergency'));

    testWidgets('the button is in every channel, and nowhere else', (t) async {
      await connect(t);
      radio.status(tower: false);
      for (final (screen, n) in [(shell(1), 0), (shell(3), 0), (shell(4), 0), (ConversationScreen(person: radio.people.first), 0), for (final c in radio.groups) (ConversationScreen(group: c), 1)]) {
        await t.pumpWidget(app(screen));
        await t.pump(const Duration(seconds: 1));
        expect(find.byType(EmergencyButton), n == 0 ? findsNothing : findsOneWidget);
        await t.pumpWidget(const SizedBox());
      }
      await leave(t);
    });
    for (final n in [0, 2]) {
      testWidgets('in Public it goes over HaLow and LoRa, and to no other channel, from $n', (t) async {
        radio.helps = true;
        known = spot;
        await connect(t);
        radio.status(tower: false);
        await hold(t, radio.groups[n]);
        expect(called(), isTrue);
        expect(numbers(), [0]);
        expect(radio.texts.single, 'SOS. EMERGENCY. I need help. I am at 51.02000, -104.03000, within 12 m. Last GPS lock: under 1 min ago.');
        expect(find.textContaining('Calling for help'), findsOneWidget);
        expect(find.textContaining('over LoRa'), findsOneWidget);
        await leave(t);
      });
    }
    for (final n in [1, 3]) {
      testWidgets('in ${n == 1 ? 'a # channel' : 'a group'} it stays there', (t) async {
        radio.helps = true;
        known = spot;
        await connect(t);
        radio.status(tower: false);
        await hold(t, radio.groups[n]);
        expect(called(), isFalse);
        expect(numbers(), [radio.groups[n].number]);
        expect(find.textContaining('SOS sent to ${radio.groups[n].name}'), findsOneWidget);
        await leave(t);
      });
    }
    testWidgets('works on a MeshCore radio, over LoRa, and the place follows', (t) async {
      found = spot;
      radio.hopcell = false;
      addTearDown(() => radio.hopcell = true);
      await connect(t);
      await hold(t, radio.groups[0]);
      expect(called(), isFalse);
      expect(numbers(), [0, 0]);
      expect(radio.texts, ['SOS. EMERGENCY. I need help. No location available. No GPS lock.', 'SOS. I am at 51.02000, -104.03000, within 12 m. Last GPS lock: under 1 min ago.']);
      expect(find.textContaining('SOS sent to Public over LoRa'), findsOneWidget);
      expect(find.textContaining('Your place was sent too'), findsOneWidget);
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/sos-sent.png'));
      await leave(t);
    });
    testWidgets('a place from 9 minutes ago says so, and a newer one follows', (t) async {
      radio.hopcell = false;
      addTearDown(() => radio.hopcell = true);
      known = {...spot, 'minutes': 9.7};
      found = spot;
      await connect(t);
      await hold(t, radio.groups[0]);
      expect(radio.texts, ['SOS. EMERGENCY. I need help. I am at 51.02000, -104.03000, within 12 m. Last GPS lock: 9 min ago.', 'SOS. I am at 51.02000, -104.03000, within 12 m. Last GPS lock: under 1 min ago.']);
      await leave(t);
    });
    testWidgets('a rough place goes out at once, and a better one follows', (t) async {
      radio.hopcell = false;
      addTearDown(() => radio.hopcell = true);
      known = {...spot, 'metres': 400.0};
      found = spot;
      await connect(t);
      await hold(t, radio.groups[0]);
      expect(radio.texts, ['SOS. EMERGENCY. I need help. I am at 51.02000, -104.03000, within 400 m. Last GPS lock: under 1 min ago.', 'SOS. I am at 51.02000, -104.03000, within 12 m. Last GPS lock: under 1 min ago.']);
      radio.texts.clear();
      found = known; // no better: not sent twice
      await t.pumpWidget(const SizedBox());
      await hold(t, radio.groups[0]);
      expect(radio.texts.length, 1);
      await leave(t);
    });
    testWidgets('an older place, or the one saved in the radio, is never sent', (t) async {
      known = found = {...spot, 'minutes': 15.0};
      radio.hopcell = false;
      addTearDown(() => radio.hopcell = true);
      await connect(t);
      await hold(t, radio.groups[0]);
      expect(radio.texts, ['SOS. EMERGENCY. I need help. No location available. Last GPS lock: 15 min ago.']);
      expect(find.textContaining('No location available'), findsWidgets);
      await leave(t);
    });
    testWidgets('a HopCell radio is not given the saved place either', (t) async {
      radio.helps = true;
      await connect(t);
      radio.status(tower: false);
      await hold(t, radio.groups[2]);
      expect([for (final f in radio.sent) if (f[0] == 0xC1 && utf8.decode(f.sublist(1)).startsWith('emergency')) utf8.decode(f.sublist(1))], ['emergency']);
      await leave(t);
    });
    testWidgets('never says it went out when it did not', (t) async {
      radio.helps = false;
      addTearDown(() {
        radio.helps = true;
        radio.refused.clear();
      });
      await connect(t);
      radio.status(tower: false);
      radio.refused.add(3);
      await hold(t, radio.groups[2]);
      expect(find.textContaining('Calling for help'), findsNothing);
      expect(find.textContaining('SOS sent'), findsNothing);
      expect(find.textContaining('NOT SENT'), findsOneWidget);
      await leave(t);
    });
  });

  group('the phone\'s GPS', () {
    const channel = MethodChannel('hopcell/place');
    final gps = PhoneGps.instance;
    final asked = <String>[];
    bool allowed = true;
    setUp(() {
      asked.clear();
      allowed = true;
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.setMockMethodCallHandler(channel, (c) async {
        asked.add('${c.method} ${c.arguments}');
        return c.method == 'allow' || c.method == 'watch' ? allowed : null;
      });
    });
    tearDown(() {
      gps.end();
      for (final k in ['phoneGps', 'placeMetres', 'sosMetres']) {
        mesh.saved.app.remove(k);
      }
      radio
        ..hopcell = true
        ..version = 5
        ..share = 0
        ..lat = 51.01
        ..lon = -104
        ..gps = ''
        ..vars = 'gps:1,gps_interval:60';
    });

    Future<void> begin(WidgetTester t) async {
      gps.start();
      await connect(t);
      if (radio.hopcell) radio.status(tower: false);
      await t.pump(const Duration(seconds: 5));
      await t.pump(const Duration(seconds: 5));
      radio.sent.clear();
    }

    Future<void> here(WidgetTester t, double lat, double metres, [double minutes = 0]) async {
      final m = channel.codec.encodeMethodCall(MethodCall('here', {'lat': lat, 'lon': -104.03, 'metres': metres, 'minutes': minutes}));
      await TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.handlePlatformMessage('hopcell/place', m, (_) {});
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
    }

    List<List<int>> to(int what) => [for (final f in radio.sent) if (f[0] == what) f];

    testWidgets('goes to a HopCell radio without GPS, as exact as each slider says', (t) async {
      await begin(t);
      expect(asked, isEmpty); // off until someone turns it on
      expect(await gps.turn(on: true), isTrue);
      await t.pump(const Duration(seconds: 1));
      expect(asked, ['allow null', 'watch [50, 300]']);
      await here(t, 51.02, 11.2, 0.5);
      expect(to(0xCF).single, [0xCF, ...le32(51020000), ...le32(-104030000), 12, 0, 30, 0]);
      expect(to(14).single.sublist(0, 9), [14, ...le32(51020000), ...le32(-104030000)]);
      expect(mesh.self!.lat, 51.02);
      // Too rough for either: a good one is kept.
      await here(t, 51.3, 900);
      expect(to(0xCF).length, 1);
      expect(to(14).length, 1);
      // It did not really move, so the radio's memory is left alone. The SOS button still gets the new time.
      await here(t, 51.0201, 12);
      expect(to(0xCF).length, 2);
      expect(to(14).length, 1);
      // Each slider counts for its own use.
      gps.setMetres(1000, sos: false);
      await t.pump(const Duration(seconds: 1));
      await here(t, 51.3, 900);
      expect(to(14).length, 2);
      expect(to(0xCF).last.sublist(0, 5), [0xCF, ...le32(51020100)]);
      gps.setMetres(5, sos: true);
      await t.pump(const Duration(seconds: 1));
      expect(asked.last, 'watch [5, 300]');
      // Off: the radio forgets it.
      await gps.turn(on: false);
      await t.pump(const Duration(seconds: 1));
      expect(to(0xCF).last, [0xCF]);
      expect(asked.last, 'stop true');
      final n = radio.sent.length;
      await here(t, 51.5, 5);
      expect(radio.sent.length, n);
      await leave(t);
    });
    testWidgets('a rough place is better than none, for an SOS only', (t) async {
      await begin(t);
      await gps.turn(on: true);
      await here(t, 51.3, 900);
      expect(to(0xCF).length, 1);
      expect(to(14), isEmpty);
      await here(t, 51.4, 300, 16); // too old for anything
      expect(to(0xCF).length, 1);
      await leave(t);
      expect(asked.last, 'stop false');
    });
    testWidgets('is not used when the radio has its own', (t) async {
      radio.gps = 'gps 15 16 9600';
      await begin(t);
      await gps.turn(on: true);
      await t.pump(const Duration(seconds: 1));
      expect(gps.own, isTrue);
      expect(asked, ['allow null']);
      await leave(t);
    });
    for (final (vars, own) in [('gps:1,gps_interval:60', true), ('gps:0', false), ('', false)]) {
      testWidgets('with a MeshCore radio that says "$vars"', (t) async {
        radio
          ..hopcell = false
          ..vars = vars;
        await begin(t);
        await gps.turn(on: true);
        await t.pump(const Duration(seconds: 1));
        await here(t, 51.02, 10);
        expect(gps.own, own);
        expect(to(14).length, own ? 0 : 1);
        expect(to(0xCF), isEmpty); // only HopCell radios know it
        await leave(t);
      });
    }
    testWidgets('never with older HopCell firmware, which puts every place in its adverts', (t) async {
      radio.version = 4;
      await begin(t);
      await gps.turn(on: true);
      await t.pump(const Duration(seconds: 1));
      expect(asked, ['allow null']);
      await leave(t);
    });
    testWidgets('stays off when Android does not allow it', (t) async {
      allowed = false;
      await begin(t);
      expect(await gps.turn(on: true), isFalse);
      expect(PhoneGps.isOn, isFalse);
      await leave(t);
    });
    testWidgets('the page: both switches and both sliders', (t) async {
      t.view.physicalSize = const Size(1080, 2900);
      t.view.devicePixelRatio = 2.6;
      addTearDown(t.view.reset);
      await begin(t);
      await t.pumpWidget(app(const PlaceScreen()));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('Set it by hand'), findsOneWidget);
      await t.tap(find.text('Use my phone\'s GPS'));
      await t.pump(const Duration(seconds: 1));
      await here(t, 51.02, 11.2);
      expect(PhoneGps.isOn, isTrue);
      expect(find.text('Set it by hand'), findsNothing);
      expect(find.textContaining('Last: within 12 m, just now'), findsOneWidget);
      await t.tap(find.text('Put my location in adverts'));
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      expect(radio.share, 1);
      expect(mesh.self!.sharePlace, 1);
      expect(find.text('Regular location: within 50 m'), findsOneWidget);
      await t.drag(find.byType(Slider).first, const Offset(400, 0));
      await t.pump(const Duration(seconds: 1));
      expect(PhoneGps.metres, 1000);
      expect(PhoneGps.sosMetres, 50);
      await t.drag(find.byType(Slider).last, const Offset(-400, 0));
      await t.pump(const Duration(seconds: 1));
      expect(PhoneGps.sosMetres, 5);
      expect(find.text('Regular location: within 1 km'), findsOneWidget);
      expect(find.text('Emergency messages: within 5 m'), findsOneWidget);
      expect(t.takeException(), isNull);
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/location-phone.png'));
      await leave(t);
    });
  });

  group('the microphone in a conversation', () {
    Future<void> tap(WidgetTester t, Finder f) async {
      await t.tap(f);
      await t.pump();
      await t.pump(const Duration(seconds: 1));
    }

    Future<void> show(WidgetTester t, Widget w) async {
      t.view.physicalSize = const Size(1080, 2400);
      t.view.devicePixelRatio = 2.6;
      addTearDown(t.view.reset);
      await t.pumpWidget(app(w));
      await t.pump(const Duration(seconds: 1));
    }

    testWidgets('goes only to that person or that group', (t) async {
      forget();
      await connect(t);
      radio.status(tower: false);
      radio.say([0xD9, ...key(1), 1, 1]);
      await t.pump(const Duration(seconds: 1));
      final all = voicePlaces();
      expect(all.where((v) => v.place == 255).map((v) => hex(v.key!)), [hex(key(1))]);
      await show(t, ConversationScreen(person: radio.people.first));
      expect(find.bySemanticsLabel('Hold to talk to Robin'), findsOneWidget);
      await show(t, ConversationScreen(key: const Key('group'), group: radio.groups[3]));
      expect(find.bySemanticsLabel('Hold to talk to Family'), findsOneWidget);
      await t.enterText(find.byType(TextField), 'Hi');
      await t.pump();
      expect(find.byTooltip('Send'), findsOneWidget); // writing: the microphone makes room for it
      expect(find.bySemanticsLabel('Hold to talk to Family'), findsNothing);
      // What the radio is told: a person by key, a group by its number and no key.
      for (final (place, who) in [(255, key(1)), (9, null)]) {
        radio.sent.clear();
        unawaited(link.sendRecording(place, who, 0, false, 2, Uint8List(200)));
        await t.pump(const Duration(seconds: 1));
        final f = radio.sent.firstWhere((f) => f[0] == 0xC2);
        expect(f[9], place);
        expect(f.sublist(10, 42), who ?? Uint8List(32));
        await t.pump(const Duration(seconds: 60));
      }
      await leave(t);
    });

    for (final (name, dark, size, text) in [('', false, const Size(1080, 2160), 1.0), ('-dark', true, const Size(1080, 2160), 1.0), ('-large', false, const Size(840, 1500), 1.6)]) {
      testWidgets('letting go sends nothing: replay, erase or send$name', (t) => open(t, ConversationScreen(person: radio.people.first), 'voice-draft$name', dark: dark, size: size, text: text, ready: () {
        forget();
        radio.status(tower: false);
        radio.say([0xD9, ...key(1), 1, 1]);
      }, then: () async {
        final talk = t.state(find.byType(ConversationScreen)) as HoldToTalk;
        Future<void> record() async {
          // The sound library is not on the computer that runs the tests, so this is what holdEnd leaves.
          talk.draft = VoiceDraft(VoiceTo(255, key(1), 'Robin'), 8, Uint8List(200));
          (t.element(find.byType(ConversationScreen))).markNeedsBuild();
          await t.pump(const Duration(seconds: 1));
        }

        bool sent() => radio.sent.any((f) => f[0] == 0xC2);
        radio.sent.clear();
        await record();
        expect(find.text('Recorded 8 seconds for Robin. Not sent yet.'), findsOneWidget);
        expect(find.byType(TextField), findsNothing);
        await tap(t, find.text('Erase'));
        expect((talk.draft, sent()), (null, false));
        expect(find.bySemanticsLabel('Hold to talk to Robin'), findsOneWidget);
        await record();
        await tap(t, find.text('Replay'));
        expect((talk.draft != null, sent()), (true, false));
        expect(find.text('This phone could not play it.'), findsOneWidget); // no sound library here. It must not cover the buttons
        // Without an answer from the radio it isn't lost.
        await tap(t, find.text('Send'));
        expect(sent(), isTrue);
        await t.pump(const Duration(seconds: 60));
        await t.pump(const Duration(seconds: 1));
        expect(talk.draft, isNotNull);
        expect(find.text('The radio did not get all of it. Try again.'), findsOneWidget);
        expect(find.text('Send').hitTestable(), findsOneWidget);
      }));
    }

    testWidgets('is grey when voice can not work, and says why', (t) async {
      await connect(t);
      radio.status(tower: false, connected: false);
      radio.say([0xD9, ...key(1), 1, 1]);
      await t.pump(const Duration(seconds: 1));
      Future<void> why(Widget w, String words) async {
        await show(t, w);
        await t.tap(find.byIcon(Icons.mic_off_outlined));
        await t.pump(const Duration(seconds: 1));
        expect(find.textContaining(words), findsOneWidget);
        for (var i = 0; i < 10; i++) {
          await t.pump(const Duration(seconds: 1)); // until the words are gone from in front of it
        }
      }

      await why(ConversationScreen(key: const Key('1'), person: radio.people.first), 'No tower in range');
      radio.status(tower: false);
      await why(ConversationScreen(key: const Key('2'), group: radio.groups[0]), 'Voice works in HopCell channels');
      link.isHopCell = false;
      await why(ConversationScreen(key: const Key('3'), person: radio.people.first), 'Voice needs a HopCell radio');
      await leave(t);
    });

    testWidgets('new voice messages are counted until their conversation is open', (t) async {
      talked();
      mesh.saved.conversations.clear();
      await connect(t);
      radio.status(tower: false);
      final robin = mesh.contact(hex(key(1)))!;
      expect(unreadIn(person: robin), 1);
      expect(link.unseen(9, null), 0); // that one was played
      await show(t, ConversationScreen(person: robin));
      await t.pump(const Duration(seconds: 1));
      expect(unreadIn(person: robin), 0);
      expect(link.recordings.first.state, isNot(3)); // seen, but not played
      await leave(t);
      forget();
    });
  });

  group('files', () {
    final link = HopCellLink.instance;
    setUpAll(() async {
      await connect();
      await Future<void>.delayed(const Duration(seconds: 5)); // it says hello first
    });
    tearDownAll(mesh.disconnect);
    setUp(() {
      radio.status(tower: false);
      link.files.clear();
      radio.sent.clear();
      radio.takesFiles = true;
    });
    final content = Uint8List.fromList(List.generate(maxFile, (i) => i * 7 + i ~/ 251 & 255));
    test('one is sent whole, and its progress is shown', () async {
      expect(await link.sendFile(255, key(1), 'map.pdf', content), isNull);
      expect(radio.uploaded, content);
      expect(link.files.single.state, 5);
      expect(link.sendingFile, isNull);
      radio.say([0xD4, ...List.filled(8, 0x77), 2]);
      expect(link.files.single.state, 2);
    });
    test('it says why one can not go', () async {
      expect(await link.sendFile(255, key(1), '../map', content), isNotNull);
      expect(await link.sendFile(255, key(1), 'map', Uint8List(maxFile + 1)), isNotNull);
      radio.takesFiles = false;
      expect(await link.sendFile(255, key(1), 'map', content), contains('Not sent'));
      radio.status(tower: false, connected: false);
      expect(await link.sendFile(255, key(1), 'map', content), contains('tower in range'));
      expect(link.files, isEmpty);
    });
    test('one is received, even when a part is lost, and confirmed once saved', () async {
      radio.waiting = content;
      radio.skip = 40;
      radio.offer(5, 'photo.jpg');
      for (var i = 0; i < 200 && !radio.sent.any((f) => f[0] == 0xC9 && f.length == 9); i++) {
        await Future<void>.delayed(const Duration(milliseconds: 50));
      }
      final f = link.files.single;
      expect(f.content, content);
      expect(f.name, 'photo.jpg');
      expect(link.unseenFiles(255, hex(key(1))), 1);
      expect(radio.sent.where((f) => f[0] == 0xC9 && f.length == 9).length, 1);
      expect(File('${folder.path}/hopcell_files/${'05' * 8}.file').existsSync(), isTrue);
      radio.offer(5, 'photo.jpg'); // offered again: not fetched twice
      await Future<void>.delayed(const Duration(milliseconds: 100));
      expect(link.files.length, 1);
      expect(radio.sent.last.length, 9);
    });
    test('a voice message is confirmed once it is saved, and again when it is offered again', () async {
      link.recordings.clear();
      final sound = List.generate(300, (i) => i & 255);
      Future<void> offer(bool parts) async {
        radio.say([0xD2, ...List.filled(8, 6), ...key(1), 255, 0, 9, 0, 0, 0, 0, 0x60, 300 & 255, 1, 0, 0]);
        for (var at = 0; parts && at < 300; at += 150) {
          radio.say([0xD3, ...List.filled(8, 6), at & 255, at >> 8, 0, 0, ...sound.sublist(at, at + 150)]);
        }
        await Future<void>.delayed(const Duration(milliseconds: 500));
      }

      int confirmed() => radio.sent.where((f) => f[0] == 0xCE && f.length == 9).length;
      await offer(true);
      expect(link.recordings.single.sound, sound);
      expect(File('${folder.path}/hopcell_recordings/${'06' * 8}.rec').existsSync(), isTrue);
      expect(confirmed(), 1);
      await offer(false);
      expect(confirmed(), 2);
      expect(link.recordings.length, 1);
      link.recordings.clear();
    });
    test('names are made safe', () {
      expect(cleanFileName('/a/b/../c.txt'), 'c.txt');
      expect(cleanFileName('..hidden'), 'hidden');
      expect(cleanFileName('a\u202Egpj.exe'), 'agpj.exe');
      expect(cleanFileName('a:b?.txt'), 'a_b_.txt');
      expect(cleanFileName(''), 'file');
      final long = cleanFileName('${'é' * 80}.jpeg');
      expect(long, endsWith('.jpeg'));
      expect(utf8.encode(long).length, lessThanOrEqualTo(maxFileName));
      expect(goodFileName(long), isTrue);
    });
    test('a saved copy never replaces another', () async {
      final d = folder.createTempSync();
      final f = SmallFile(id: 'x', idBytes: Uint8List(8), from: key(1), place: 255, name: 'a.txt', mine: false, sent: now, content: Uint8List.fromList([1, 2]), have: 2);
      expect(await saveCopy(f, into: d), 'a.txt');
      expect(await saveCopy(f, into: d), 'a (2).txt');
      expect(File('${d.path}/a (2).txt').readAsBytesSync(), [1, 2]);
      expect(await saveCopy(f, into: Directory('${d.path}/none')), isNull);
    });
    test('a photo is made small, and loses its place', () {
      final p = img.Image(width: 1600, height: 1200);
      for (final x in p) {
        x.setRgb(x.x * 13 ^ x.y * 7, x.x * x.y, x.y * 31);
      }
      p.exif.imageIfd['Software'] = 'secret place';
      final big = img.encodeJpg(p, quality: 95);
      expect(latin1.decode(big).contains('secret place'), isTrue);
      final small = shrinkPhoto(big)!;
      expect(small.length, lessThanOrEqualTo(maxFile));
      expect(latin1.decode(small).contains('secret place'), isFalse);
      expect(img.decodeJpg(small), isNotNull);
      expect(shrinkPhoto(Uint8List.fromList([1, 2, 3])), isNull);
    });
  });
  testWidgets('nothing happens to one until it is tapped', (t) async {
    final link = HopCellLink.instance;
    link.files.add(SmallFile(id: 'f1', idBytes: Uint8List(8), from: key(1), place: 255, name: 'Trail map.pdf', mine: false, sent: ago(1), content: Uint8List(83000), have: 83000));
    await open(t, ConversationScreen(person: radio.people.first), 'file', then: () async {
      await t.tap(find.text('Trail map.pdf'));
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(seconds: 1));
      expect(find.text('Save to Downloads'), findsOneWidget);
    });
    expect(link.unseenFiles(255, hex(key(1))), 0);
    link.files.clear();
  });
  testWidgets('Public has no file button', (t) async {
    await connect(t);
    radio.status(tower: false);
    radio.say([0xD9, ...key(1), 1, 1]);
    for (final (screen, n) in [(ConversationScreen(group: radio.groups[1]), 0), (ConversationScreen(group: radio.groups[0]), 0), (ConversationScreen(group: radio.groups[2]), 0), (ConversationScreen(group: radio.groups[3]), 1), (ConversationScreen(person: radio.people.first), 1)]) {
      await t.pumpWidget(MaterialApp(theme: hopTheme(Look.day), home: screen));
      await t.pump(const Duration(seconds: 1));
      expect(find.byTooltip('Send a photo or file'), n == 0 ? findsNothing : findsOneWidget);
      await t.pumpWidget(const SizedBox());
    }
    await leave(t);
  });
  group('updating the app', () {
    final u = AppUpdate.instance;
    final apk = Uint8List.fromList(List.generate(300000, (i) => i * 31 & 255));
    final opened = <String>[];
    var tag = 'v1.0.2', body = apk, stop = false;
    final asked = <String?>[];
    setUp(() {
      AppUpdate.pause = const Duration(milliseconds: 20);
      opened.clear();
      asked.clear();
      body = apk;
      stop = false;
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger.setMockMethodCallHandler(const MethodChannel('hopcell/update'), (c) async {
        opened.add(c.arguments as String);
        return null;
      });
      AppUpdate.client = () => MockClient.streaming((r, _) async {
        if (r.url.host == 'api.github.com') {
          return http.StreamedResponse(Stream.value(utf8.encode(jsonEncode({
            'tag_name': tag,
            'assets': [{'name': 'hopcell.apk', 'size': apk.length, 'digest': 'sha256:${sha256.convert(apk)}', 'browser_download_url': 'https://github.com/bclml/hopcell/releases/download/$tag/hopcell.apk'}],
          }))), 200);
        }
        final range = r.headers['Range'];
        asked.add(range);
        final from = range == null ? 0 : int.parse(range.substring(6, range.length - 1));
        Stream<List<int>> parts() async* {
          for (var i = from; i < body.length; i += 10000) {
            if (stop && i >= 100000) throw const SocketException('lost');
            yield body.sublist(i, i + 10000);
          }
        }
        return http.StreamedResponse(parts(), range == null ? 200 : 206);
      });
    });
    tearDownAll(() async {
      AppUpdate.client = http.Client.new;
      u.newer = null;
    });
    test('a newer version is downloaded, checked and handed to the installer', () async {
      tag = 'v1.0.2';
      await u.check();
      expect(u.newer, '1.0.2');
      await u.install();
      expect(u.wrong, isNull);
      expect(File(opened.single).readAsBytesSync(), apk);
      await u.install(); // the person said no the first time: not downloaded twice
      expect(opened.length, 2);
      expect(asked.length, 1);
    });
    test('a lost download goes on by itself, from where it was', () async {
      tag = 'v1.0.3';
      await u.check();
      stop = true;
      unawaited(Future.delayed(const Duration(milliseconds: 60), () => stop = false));
      await u.install();
      expect(u.wrong, isNull);
      expect(asked.first, isNull);
      expect(asked.skip(1), everyElement('bytes=100000-'));
      expect(asked.length, greaterThan(1));
      expect(File(opened.single).readAsBytesSync(), apk);
    });
    test('it stops when nothing arrives any more, and goes on when asked again', () async {
      tag = 'v1.0.31';
      await u.check();
      stop = true;
      await u.install();
      expect(u.wrong, contains('stopped'));
      expect(opened, isEmpty);
      stop = false;
      await u.install();
      expect(asked.last, 'bytes=100000-');
      expect(File(opened.single).readAsBytesSync(), apk);
    });
    test('a changed file is never installed', () async {
      tag = 'v1.0.4';
      await u.check();
      body = Uint8List(apk.length);
      await u.install();
      expect(opened, isEmpty);
      expect(u.wrong, contains('damaged'));
      body = apk;
      await u.install();
      expect(opened.length, 1);
    });
    test('the same or an older version is not offered, and old downloads are removed', () async {
      for (final t in ['v1.0.0', 'v0.9.9']) {
        tag = t;
        await u.check();
        expect(u.newer, isNull);
      }
      expect(Directory('${folder.path}/update').existsSync(), isFalse);
      for (final (a, b) in [('1.0.10', '1.0.9'), ('2026.12.27-1', '1.0.9'), ('2026.12.27-2', '2026.12.27-1'), ('2026.12.27-10', '2026.12.27-9'), ('2026.12.28-1', '2026.12.27-3'), ('2027.01.01-1', '2026.12.31-2')]) {
        expect(AppUpdate.isNewer(a, b), isTrue);
        expect(AppUpdate.isNewer(b, a), isFalse);
      }
      expect(AppUpdate.isNewer('2026.12.27-1', '2026.12.27-1'), isFalse);
      expect([for (final n in [8, 2026122701, 2027010512]) firmwareName(n)], ['8', '2026.12.27-1', '2027.01.05-12']);
    });
  });
  testWidgets('every tab has the dot, and it flashes', (t) => open(t, shell(0), 'dot', then: () async {
    radio.say([0x88, 1]);
    await t.pump();
    expect(t.state<DataDotState>(find.byType(DataDot).first).lit, isTrue);
  }));
  testWidgets('the dot flashes once for each thing received, and not otherwise', (t) async {
    final frames = StreamController<Uint8List>.broadcast(sync: true);
    await t.pumpWidget(MaterialApp(theme: hopTheme(Look.day), home: DataDot(frames: frames.stream)));
    bool lit() => t.state<DataDotState>(find.byType(DataDot)).lit;
    for (final quiet in [24, 0xD0, 0xDB, 0xDF, 0x82]) {
      frames.add(Uint8List.fromList([quiet, 1]));
      expect(lit(), isFalse);
    }
    frames.add(Uint8List.fromList([0x88, 1]));
    expect(lit(), isTrue);
    await t.pump(const Duration(milliseconds: 200));
    expect(lit(), isFalse);
    await t.pump(const Duration(seconds: 3));
    expect(lit(), isFalse);
    await t.pumpWidget(const SizedBox());
    unawaited(frames.close());
  });
  testWidgets('recordings', (t) => open(t, const RecordingsScreen(), 'recordings'));
  testWidgets('ready-made messages', (t) => open(t, const ReadyScreen(), 'messages'));
  testWidgets('command line', (t) => open(t, const CommandScreen(), 'commands'));
  testWidgets('report', (t) => open(t, const ReportScreen(), 'report'));

  Widget bar() => const Scaffold(body: Align(alignment: Alignment.topRight, child: Padding(padding: EdgeInsets.all(24), child: SignalPill())));
  Future<void> tapPill(WidgetTester t) async {
    await t.tap(find.byType(SignalPill));
    await t.pump(const Duration(seconds: 1));
    await t.pump(const Duration(seconds: 1));
  }

  testWidgets('bars on a MeshCore radio', (t) async {
    radio.hopcell = false;
    addTearDown(() => radio.hopcell = true);
    await open(t, bar(), 'signal-meshcore', then: () async {
      expect(mesh.signal.$1, 0); // no repeater yet
      expect(find.byType(Bars), findsOneWidget);
      expect(find.text('LoRa'), findsOneWidget);
      // Through repeaters 11 and 22: it was 22 that it heard.
      void via(int tower, int snr) => radio.say([0x88, snr * 4 & 255, 0xA0, 0x15, 2, 0x11, tower, 1, 2, 3]);
      via(0x22, -6);
      await t.pump();
      expect(mesh.signal.$1, 1);
      radio.say([0x88, 40, 0xC0, 0x15, 0, 1, 2, 3]); // straight from someone's radio
      expect(mesh.signal.$1, 1);
      via(0x33, 5);
      expect(mesh.signal.$1, 4);
      via(0x22, 1); // still not the nearest
      expect(mesh.signal.$1, 4);
      via(0x33, -2); // the same one again, weaker
      expect(mesh.signal.$1, 3);
      via(0x33, 9);
      await t.pump();
      expect(t.widget<Bars>(find.byType(Bars)).bars, 5);
      await t.tap(find.byType(Bars));
      await t.pump(const Duration(seconds: 1));
      expect(find.textContaining('Signal between your radio and the nearest repeater: 5 of 5'), findsOneWidget);
    });
  });
  test('which repeater a packet came from', () {
    Uint8List advert(int kind) => Uint8List.fromList([0x11, 0, 0x77, ...List.filled(99, 0), kind, 1, 2]);
    expect(towerHeard(advert(0x82)), 0x77);
    expect(towerHeard(advert(0x81)), null); // someone's radio
    expect(towerHeard(Uint8List.fromList([0x15, 0x42, 1, 2, 3, 4, 9])), 3); // two bytes each
    expect(towerHeard(Uint8List.fromList([0x14, 0, 0, 0, 0, 1, 0x55, 9])), 0x55);
    expect(towerHeard(Uint8List.fromList([0x16, 1, 0x55, 9])), null); // where it goes, not where it was
    expect(towerHeard(Uint8List.fromList([0x2E, 0, 0x92, 20, 1, 2, 3, 4, 0x66])), 0x66);
    for (final bad in [<int>[], [0x15], [0x15, 63, 1], [0x10, 1, 2]]) {
      expect(towerHeard(Uint8List.fromList(bad)), null);
    }
  });
  testWidgets('bars without a radio', (t) async {
    await t.pumpWidget(app(bar()));
    await t.pump(const Duration(seconds: 1));
    expect(find.byType(Bars), findsOneWidget);
    expect(find.text('Connect'), findsOneWidget);
  });
  testWidgets('bars, registered', (t) => open(t, bar(), 'signal-registered', then: () async {
    await tapPill(t);
    expect(find.text('Registered'), findsOneWidget);
    expect(find.text('Ask for a key'), findsNothing);
  }));
  void unregistered() {
    radio.status(tower: false, connected: false);
    meter(6, false, 2, 2, -112);
  }

  testWidgets('bars, not registered', (t) => open(t, bar(), 'signal-not-registered', ready: unregistered, then: () async {
    await tapPill(t);
    expect(find.text('Not registered'), findsOneWidget);
    expect(find.text('Ask for a key'), findsOneWidget);
  }));
  testWidgets('ask for a key', (t) => open(t, bar(), 'ask', ready: unregistered, then: () async {
    await tapPill(t);
    await t.tap(find.text('Ask for a key'));
    await t.pump(const Duration(seconds: 1));
    await t.pump(const Duration(seconds: 1));
    expect(find.textContaining('K7QF-2M9X'), findsOneWidget);
  }));

  testWidgets('a long command goes in parts, in order', (t) async {
    await connect(t);
    radio.sent.clear();
    final line = 'setup ${'ab' * 300}';
    await link.command(line);
    expect(radio.sent.every((f) => f.length <= 161), isTrue);
    expect(radio.sent.sublist(0, radio.sent.length - 1).every((f) => f[0] == 0xCB), isTrue);
    expect(radio.sent.last[0], 0xC1);
    expect(utf8.decode([for (final f in radio.sent) ...f.skip(1)]), line);
    await leave(t);
  });
  group('your own repeaters:', () {
    const lock = MethodChannel('hopcell/lock');
    final m = TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    final asked = <String>[];
    bool? you = true;
    setUp(() {
      barn = PretendBarn();
      radio.version = 6;
      you = true;
      asked.clear();
      Boxes.instance
        ..all.clear()
        ..reports.clear()
        ..notes.clear();
      mesh.saved.app.remove('boxAlerts');
      m.setMockMethodCallHandler(lock, (c) async {
        asked.add(c.arguments as String);
        return you;
      });
    });
    tearDown(() {
      radio.version = 5;
      m.setMockMethodCallHandler(lock, null);
    });
    void ready() => radio.status(tower: false);
    Box mine() => Box(key(50), 'Barn hill', owner: true, kept: true, version: 6);
    Future<void> wait(WidgetTester t, [int s = 3]) async {
      for (var i = 0; i < s; i++) {
        await t.pump(const Duration(seconds: 1));
      }
    }

    test('a recovery file opens with its password, and with nothing else', () async {
      final code = RecoveryCode.read(['code|${'32' * 32}|${'5a' * 20}|Barn hill'])!, file = await code.lock('correct horse 7');
      for (final secret in ['5a' * 20, '32' * 32, 'Barn', 'horse']) {
        expect(file.contains(secret), isFalse);
      }
      expect(file, isNot(await code.lock('correct horse 7')));
      final again = (await RecoveryCode.open(file, 'correct horse 7'))!;
      expect((again.key, again.code, again.name), (code.key, code.code, code.name));
      expect(await RecoveryCode.open(file, 'correct horse 8'), isNull);
      final j = jsonDecode(file) as Map<String, dynamic>;
      for (final k in ['salt', 'nonce', 'locked']) {
        final v = j[k] as String, other = jsonEncode({...j, k: '${v[0] == '0' ? '1' : '0'}${v.substring(1)}'});
        expect(await RecoveryCode.open(other, 'correct horse 7'), isNull, reason: k);
      }
      for (final bad in ['', '{}', 'hello', '[1]', jsonEncode({...j, 'locked': 'zz'}), jsonEncode({...j, 'locked': 5}), jsonEncode({...j, 'HopCell tower recovery': 2})]) {
        expect(RecoveryCode.isOne(bad), isFalse, reason: bad);
      }
      expect(RecoveryCode.read(['Only the owner can do that.']), isNull);
    });

    const robin = '0101010101010101010101010101010101010101010101010101010101010101', sam = '0202020202020202020202020202020202020202020202020202020202020202';
    const saved = ['own name Barn hill', 'relay 1 use relay', 'relay 1 name Yard light', 'relay 1 mode switch', 'relay 1 closed closed', 'relay 1 allow $robin Robin', 'device relay1 4', 'device relay2 5', 'pin 482913', 'low 30', 'lora 910525 62500 7 5 20', 'channel 44', 'uplink off', 'place 51.020000 -104.030000', 'map on', 'updates off', 'follow on', 'alone off', 'yourbook on'];
    test('a tower backup: what it may hold, and what it changes', () async {
      final b = TowerBackup('32' * 32, 'Barn hill', now, saved), file = await b.lock('correct horse 7');
      for (final secret in ['482913', robin, 'Barn', '51.02', 'horse']) {
        expect(file.contains(secret), isFalse);
      }
      final again = (await TowerBackup.open(file, 'correct horse 7'))!;
      expect((again.key, again.name), (b.key, b.name));
      expect(again.lines, saved);
      expect(await TowerBackup.open(file, 'correct horse 8'), isNull);
      // A recovery file is something else, both ways.
      expect(RecoveryCode.isOne(file), isFalse);
      final code = await RecoveryCode('32' * 32, '5a' * 20, 'Barn hill').lock('correct horse 7');
      expect(TowerBackup.file.isOne(code), isFalse);
      expect(await TowerBackup.open(code.replaceFirst('HopCell tower recovery', 'HopCell tower backup'), 'correct horse 7'), isNull);
      // Orders that give the tower away, open something, or belong to nobody's settings.
      for (final bad in ['own give $robin Robin', 'own backup $robin Robin', 'own unlock', 'own code', 'relay 1 on', 'relay 1 remove $robin', 'relay 4 use relay', 'claim $robin Robin', 'restart', 'low 30\nrelay 1 on', 'setup 00', 'map clear', 'role radio', '']) {
        expect(TowerBackup.allowed(bad), isFalse, reason: bad);
      }
      final wild = await TowerBackup(b.key, b.name, now, [...saved, 'relay 2 on', 'own give $robin Robin']).lock('correct horse 7');
      expect((await TowerBackup.open(wild, 'correct horse 7'))!.lines, saved);
      // Everything has to arrive.
      expect(TowerBackup.read([for (final l in saved) 'keep|$l']), isNull);
      expect(TowerBackup.read(['Only the owner can do that.']), isNull);
      expect(TowerBackup.read([for (final l in saved) 'keep|$l', 'keep|end']), saved);
      // Only what is different, and in a safe order.
      expect(b.changes(saved), isEmpty);
      final other = [
        for (final l in saved) if (!l.contains('allow') && !l.startsWith('device') && !l.startsWith('channel') && !l.startsWith('low')) l,
        'relay 1 allow $sam Sam', 'device relay1 5', 'device relay2 4', 'device led 47', 'channel 37', 'low 50',
      ];
      final orders = b.changes(other);
      expect(orders, ['relay 1 remove $sam', 'device relay1 off', 'device relay2 off', 'device led off', 'device relay1 4', 'device relay2 5', 'relay 1 allow $robin Robin', 'low 30', 'channel 44']);
      expect(TowerBackup.people(orders, other), ['Sam may no longer use relay 1', 'Robin may use relay 1']);
      expect([for (final o in orders) if (TowerBackup.needsRestart(o)) o].length, 6);
    });

    testWidgets('a backup of a tower is made and put back', (t) => open(t, BoxScreen(mine()), 'box-backup', ready: () {
      ready();
      barn.settings.addAll(saved);
    }, then: () async {
      await wait(t);
      final context = t.element(find.byType(BoxScreen));
      await t.scrollUntilVisible(find.text('Backup'), 300, scrollable: find.byType(Scrollable).first);
      await t.tap(find.text('Backup'));
      await wait(t);
      expect(find.text('Save a backup'), findsOneWidget);
      expect(find.text('Put a backup back'), findsOneWidget);
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/box-backup-choice.png'));
      await t.tap(find.text('Save a backup'));
      await wait(t);
      await t.tap(find.text('Next'));
      await wait(t);
      you = false;
      for (var i = 0; i < 2; i++) {
        await t.enterText(find.byType(TextField), 'correct horse 7');
        await t.tap(find.text('Next'));
        await wait(t);
      }
      expect(asked.last, 'Back up Barn hill');
      expect(barn.orders, isNot(contains('backup')));
      // Back again. Without a yes, nothing changes.
      final file = TowerBackup('32' * 32, 'Barn hill', now, [for (final l in saved) l == 'low 30' ? 'low 40' : l.contains(robin) ? 'relay 1 allow $sam Sam' : l]);
      Future<void> put(String button) async {
        unawaited(putBackup(context, mine(), file));
        await wait(t);
        await t.tap(find.text(button));
        await wait(t, 6);
      }

      await put('Cancel');
      expect(barn.orders.where((o) => o != 'box' && o != 'backup'), isEmpty);
      unawaited(putBackup(context, mine(), file));
      await wait(t);
      expect(find.textContaining('Sam may use relay 1'), findsOneWidget);
      expect(find.textContaining('Robin may no longer use relay 1'), findsOneWidget);
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('pictures/box-backup-ask.png'));
      await t.tap(find.text('Put it back')); // the fingerprint says no
      await wait(t);
      expect(barn.orders.where((o) => o != 'box' && o != 'backup'), isEmpty);
      you = true;
      barn.refuses.add('low 40');
      await put('Put it back');
      expect(find.text('Not everything was taken'), findsOneWidget);
      expect(find.textContaining('low 40'), findsOneWidget);
      await t.tap(find.text('OK'));
      await wait(t);
      barn.refuses.clear();
      barn.orders.clear();
      await put('Put it back');
      expect(barn.orders.where((o) => o != 'box' && o != 'backup'), ['low 40']); // only what was left
      expect(file.changes(barn.settings), isEmpty);
      unawaited(putBackup(context, mine(), file));
      await wait(t);
      expect(find.text('The tower has all these settings already.'), findsOneWidget);
      await wait(t, 6);
    }));

    testWidgets('making a recovery code asks for a password twice, and for you', (t) => open(t, BoxScreen(mine()), 'box-recovery', ready: ready, then: () async {
      await wait(t);
      Future<void> start(String a, String b) async {
        await t.scrollUntilVisible(find.text('Recovery code'), 300, scrollable: find.byType(Scrollable).first);
        await t.tap(find.text('Recovery code'));
        await wait(t);
        await t.tap(find.text('Next'));
        await wait(t);
        for (final p in [a, b]) {
          await t.enterText(find.byType(TextField), p);
          await t.tap(find.text('Next'));
          await wait(t);
          if (p.length < 10) return;
        }
      }
      await start('short', '');
      await wait(t, 5);
      await start('correct horse 7', 'correct horse 8');
      await wait(t, 5);
      expect(barn.orders, isNot(contains('own code')));
      you = false;
      await start('correct horse 7', 'correct horse 7');
      expect(asked.last, 'Make a recovery code for Barn hill');
      expect(barn.orders, isNot(contains('own code')));
      expect(find.text('Not made yet. Without one, a lost radio is a lost tower'), findsOneWidget);
    }));

    testWidgets('the list, and a code to compare before the first use', (t) => open(t, const BoxesScreen(), 'box-list', ready: ready, then: () async {
      await wait(t, 8);
      expect(find.text('New. Tap to check its code'), findsOneWidget);
      expect(find.textContaining('claim ${'63' * 32} Jordan'), findsOneWidget);
      await t.tap(find.text('Barn hill'));
      await wait(t);
      expect(find.textContaining('K7QF0-2M9XA'), findsOneWidget);
      await t.tap(find.text('Cancel'));
      await wait(t);
      expect(barn.kept, isFalse);
      await t.tap(find.text('Barn hill'));
      await wait(t);
      await t.tap(find.text('It\'s the same'));
      await wait(t);
      expect(barn.kept, isTrue);
      expect(find.text('Yard light'), findsOneWidget);
      await t.pageBack();
      await wait(t);
    }));

    testWidgets('a relay asks for the fingerprint first', (t) => open(t, BoxScreen(mine()), 'box-page', ready: ready, then: () async {
      await wait(t);
      you = false;
      await t.tap(find.text('Press'));
      await wait(t);
      expect(asked, ['Press Gate']);
      expect(barn.orders.where((o) => o != 'box'), isEmpty);
      you = null;
      await t.tap(find.text('Press'));
      await wait(t);
      expect(find.textContaining('Set a screen lock'), findsOneWidget);
      expect(barn.orders.where((o) => o != 'box'), isEmpty);
      await wait(t, 6);
      you = true;
      await t.tap(find.text('Press'));
      await wait(t);
      await t.tap(find.byType(Switch).first);
      await wait(t);
      expect(barn.orders.where((o) => o != 'box'), ['relay 2 on', 'relay 1 on']);
      expect(t.widget<Switch>(find.byType(Switch).first).value, isTrue);
      await wait(t, 8);
    }));

    testWidgets('an update that came by itself waits for its owner', (t) => open(t, BoxScreen(mine()), 'box-update', ready: ready, then: () async {
      barn.update = 'ab12cd34ab12cd34';
      barn.loraBoard = 'Version 1';
      await t.tap(find.byTooltip('Read again'));
      await wait(t);
      expect(find.text('Update 9 is here'), findsOneWidget);
      expect(find.textContaining('Signed by'), findsOneWidget);
      barn.orders.clear();
      await t.tap(find.text('Install'));
      await wait(t);
      await t.tap(find.text('Cancel'));
      await wait(t);
      expect(barn.orders.where((o) => o != 'box'), isEmpty);
      // One that isn't signed says so, twice.
      barn.signed = false;
      await t.tap(find.byTooltip('Read again'));
      await wait(t);
      expect(find.textContaining('Not signed'), findsOneWidget);
      await t.tap(find.text('Install'));
      await wait(t);
      expect(find.textContaining('a bad one can take the tower over'), findsOneWidget);
      await t.tap(find.widgetWithText(FilledButton, 'Install').last);
      await wait(t);
      expect(barn.orders, contains('update ab12cd34ab12cd34'));
      await wait(t, 8);
      barn.signed = true;
      await t.tap(find.byTooltip('Read again'));
      await wait(t);
    }));

    testWidgets('a sensor or relay, its name and its people', (t) => open(t, BoxScreen(mine()), 'box-relay', ready: ready, then: () async {
      await wait(t);
      await t.tap(find.byTooltip('Settings of Yard light'));
      await wait(t);
      expect(find.text('Who may use it'), findsOneWidget);
      await t.scrollUntilVisible(find.byTooltip('Remove Robin'), 200, scrollable: find.byType(Scrollable).last);
      await t.tap(find.byTooltip('Remove Robin'));
      await wait(t);
      expect(barn.orders, contains('relay 1 remove ${'01' * 32}'));
      expect(find.byTooltip('Remove Robin'), findsNothing);
      await t.pageBack();
      await wait(t);
      await t.tap(find.byTooltip('Settings of Relay 3'));
      await wait(t);
      await t.tap(find.text('Sensor'));
      await wait(t);
      expect(barn.orders, contains('relay 3 use sensor'));
      expect(find.text('Tank is full'), findsOneWidget);
      expect(find.text('Who gets the alerts'), findsOneWidget);
    }));

    testWidgets('someone else\'s gate: only what you may use', (t) => open(t, BoxScreen(Box(key(51), 'Lake gate', kept: true)), 'box-guest', ready: ready, then: () async {
      await wait(t);
      expect(find.text('Press'), findsOneWidget);
      expect(find.text('Owners'), findsNothing);
      expect(find.byTooltip('Settings of Lake gate'), findsNothing);
    }));

    testWidgets('no answer is said, and nothing is repeated by itself', (t) => open(t, BoxScreen(mine()), 'box-silent', ready: ready, then: () async {
      await wait(t);
      barn.orders.clear();
      barn.silent = 3;
      await t.tap(find.text('Press'));
      await wait(t);
      expect(barn.orders, ['relay 2 on']);
      expect(find.textContaining('It didn\'t answer'), findsWidgets);
      await wait(t, 6);
    }));

    testWidgets('a typed relay command asks too', (t) => open(t, const CommandScreen(), 'box-typed', ready: ready, then: () async {
      radio.sent.clear();
      you = false;
      await t.enterText(find.byType(TextField), 'relay 1 on');
      await t.tap(find.byTooltip('Send'));
      await wait(t);
      expect(radio.sent.where((f) => f[0] == 0xC1), isEmpty);
      you = true;
      await t.tap(find.byTooltip('Send'));
      await wait(t);
      expect(asked, ['relay 1 on', 'relay 1 on']);
      expect(radio.sent.where((f) => f[0] == 0xC1).length, 1);
    }));

    testWidgets('orders wait for each other', (t) async {
      await connect(t);
      ready();
      final a = Boxes.instance.order(key(50), 'box'), b = Boxes.instance.order(key(50), 'low');
      await wait(t);
      expect((await a).first, startsWith('box|'));
      expect(await b, ['low|30']);
      radio.status(tower: true);
      await expectLater(Boxes.instance.order(key(50), 'box'), throwsA(isA<BoxProblem>()));
      await leave(t);
    });

    testWidgets('an alert shows once, and the radio hears that it came', (t) async {
      await connect(t);
      ready();
      final shown = <String>[];
      final before = Boxes.instance.onAlert;
      Boxes.instance.onAlert = (_, name, text) => shown.add('$name: $text');
      final alert = [0xE5, ...key(50).sublist(0, 6), ...List.filled(16, 8), ...le32(seconds(ago(1))), 9, ...utf8.encode('Barn hill'), ...utf8.encode('Tank is low')];
      radio.say(alert);
      radio.say(alert);
      await wait(t);
      expect(shown, ['Barn hill: Tank is low']);
      expect(radio.sent.where((f) => f[0] == 0xE5).length, 2);
      expect(Boxes.instance.alerts.single.$3, 'Tank is low');
      Boxes.instance.onAlert = before;
      await leave(t);
    });

    testWidgets('a week of battery and sun', (t) => open(t, HistoryScreen(name: 'Barn hill', ask: (x) => Boxes.instance.order(key(50), x)), 'box-history', ready: ready, then: () async {
      await wait(t);
      expect(find.text('Tells the owners below 30%'), findsOneWidget);
      expect(find.text('Battery'), findsOneWidget);
      await t.tap(find.text('Low battery alert'));
      await wait(t);
      await t.tap(find.text('Below 40%'));
      await wait(t);
      expect(find.text('Tells the owners below 40%'), findsOneWidget);
    }));

    testWidgets('all settings of a repeater go to it, not to the radio', (t) => open(t, DeviceScreen(name: 'Barn hill', ask: (x) => Boxes.instance.order(key(50), x)), 'box-settings', ready: ready, then: () async {
      radio.sent.clear();
      await t.tap(find.text('HaLow channel'));
      await wait(t);
      await t.tap(find.text('39, 1 MHz wide'));
      await wait(t);
      expect(barn.orders, ['channel 39']);
      expect(radio.sent.where((f) => f[0] == 0xC1), isEmpty);
      await wait(t, 6);
    }));

    testWidgets('link test', (t) => open(t, const LinkTestScreen(), 'tool-link', ready: ready, then: () async {
      await t.tap(find.text('Test the link to its tower'));
      await wait(t, 12);
      expect(find.text('To Water tower: 1.8 Mbit/s'), findsOneWidget);
      expect(find.text('4% lost'), findsOneWidget);
    }));

    testWidgets('quietest channel', (t) => open(t, const QuietScreen(), 'tool-quiet', ready: ready, then: () async {
      await t.tap(find.text('Look now'));
      await wait(t, 18);
      expect(find.text('920.5 MHz, nobody else'), findsOneWidget);
      expect(t.getTopLeft(find.text('Channel 37, 1 MHz wide')).dy, lessThan(t.getTopLeft(find.text('Channel 44, 8 MHz wide')).dy));
    }));

    testWidgets('bulletin board', (t) {
      barn.note('Free firewood at the end of Pine Road', 1, 7);
      return open(t, const BoardScreen(), 'tool-board', ready: ready, then: () async {
        await wait(t);
        expect(find.text('Free firewood at the end of Pine Road'), findsOneWidget);
        expect(find.byTooltip('Remove this note'), findsNothing);
        await t.tap(find.text('Write a note'));
        await wait(t);
        await t.enterText(find.byType(TextField).last, 'Potluck on Friday');
        await t.tap(find.text('Next'));
        await wait(t);
        await t.tap(find.text('For 3 days'));
        await wait(t);
        expect(find.text('Potluck on Friday'), findsOneWidget);
        expect(find.byTooltip('Remove this note'), findsOneWidget);
        barn.board = 2;
        await t.tap(find.text('Write a note'));
        await wait(t);
        await t.enterText(find.byType(TextField).last, 'One more');
        await t.tap(find.text('Next'));
        await wait(t);
        await t.tap(find.text('For a day'));
        await wait(t);
        expect(find.text('The board is full.'), findsOneWidget);
      });
    });

    testWidgets('towers to look back at', (t) {
      barn.kept = true;
      return open(t, const PickHistoryScreen(), 'tool-history', ready: ready, then: () async {
        await wait(t);
        expect(find.text('Barn hill'), findsOneWidget);
        expect(find.text('Lake gate'), findsNothing); // not yours
      });
    });

    test('a backup keeps pins and messages, and nothing else that a radio could be told', () {
      final all = {
        'HopCell backup': 1, 'made': '2026-12-27T00:00:00Z', 'app': <String, dynamic>{}, 'contacts': <dynamic>[], 'channels': <dynamic>[],
        'radio': {'name': 'A', 'khz': 910525, 'hz': 62500, 'sf': 7, 'cr': 5, 'power': 22, 'knobs': <String, dynamic>{}, 'lines': ['device gps 17 18', 'message 1 Public: On my way', 'wipe everything', 'relay 1 on', 'device led 47\nrelay 1 on', 7]},
      };
      expect(Backup.read(jsonEncode(all))!.radio!['lines'], ['device gps 17 18', 'message 1 Public: On my way']);
      (all['radio']! as Map).remove('lines');
      expect(Backup.read(jsonEncode(all))!.radio!['lines'], isNull);
    });
  });
  group('networks', () {
    const lock = MethodChannel('hopcell/lock');
    final m = TestWidgetsFlutterBinding.ensureInitialized().defaultBinaryMessenger;
    final asked = <String>[];
    bool? you = true;
    setUp(() {
      net = PretendNet()..on = true;
      radio.version = netFirmware;
      you = true;
      asked.clear();
      mesh.saved.app
        ..remove('netNews')
        ..remove('netChannel');
      Networks.instance
        ..tower = null
        ..setup = null
        ..start();
      m.setMockMethodCallHandler(lock, (c) async {
        asked.add(c.arguments as String);
        return you;
      });
    });
    tearDown(() {
      radio.version = 5;
      net = PretendNet();
      mesh.saved.app
        ..remove('netNews')
        ..remove('netChannel');
      m.setMockMethodCallHandler(lock, null);
    });
    void ready() => radio.status(tower: false);
    Future<void> wait(WidgetTester t, [int s = 3]) async {
      for (var i = 0; i < s; i++) {
        await t.pump(const Duration(seconds: 1));
      }
    }
    Future<void> tap(WidgetTester t, Finder f) async {
      if (f.evaluate().isEmpty) {
        t.state<ScrollableState>(find.byType(Scrollable).first).position.jumpTo(0);
        await t.pump();
      }
      if (f.evaluate().isEmpty) await t.scrollUntilVisible(f, 300, scrollable: find.byType(Scrollable).first);
      await t.ensureVisible(f.first);
      await wait(t, 1);
      await t.tap(f.first);
      await wait(t);
    }

    testWidgets('the page, and an answer to a vote', (t) => open(t, const NetworksScreen(), 'net-page', ready: ready, then: () async {
      await wait(t);
      for (final s in ['Pine Road', 'Sam', 'Valley', 'Remove the tower Dam', 'Mill tower']) {
        expect(find.text(s), findsOneWidget, reason: s);
      }
      expect(find.text('Lake tower'), findsNothing); // joined already
      expect(find.textContaining('Your vote is missing'), findsOneWidget);
      await tap(t, find.text('Let someone join'));
      expect(find.textContaining('owner ${'77' * 32}'), findsOneWidget);
      await tap(t, find.text('Close'));
      await tap(t, find.text('Remove the tower Dam'));
      expect(find.text('Why: Always off'), findsOneWidget);
      expect(find.text('3 days left'), findsOneWidget);
      you = false;
      await tap(t, find.text('Yes'));
      expect(net.heard, isEmpty);
      you = true;
      await tap(t, find.text('Yes'));
      expect(net.heard, ['net yes ${PretendNet.id('c1')}']);
      expect(find.text('You voted yes.'), findsOneWidget);
      expect(find.text('No'), findsNothing);
      await t.pageBack();
      await wait(t);
    }));

    for (final dark in [false, true]) {
      testWidgets('untouched, ${dark ? 'night' : 'day'}', (t) => open(t, const NetworksScreen(), 'networks${dark ? '-night' : ''}', ready: ready, dark: dark, then: () => wait(t)));
    }
    testWidgets('on a small phone with large letters', (t) => open(t, const NetworksScreen(), 'networks-large', ready: ready, size: const Size(832, 1480), text: 2, then: () => wait(t)));

    testWidgets('one vote', (t) => open(t, VoteScreen(PretendNet.id('c1')), 'net-vote', ready: ready, then: () => wait(t)));

    testWidgets('a question to a radio that just went away has no answer, and the report still has its log', (t) async {
      await connect(t);
      radio.status(tower: false);
      expect(link.ready, hasLength(16));
      expect(link.written.map((m) => m.number), [1, 2, 3, 4]);
      radio.gone = true;
      addTearDown(() => radio.gone = false);
      expect(await link.ask('report'), isEmpty);
      expect(link.events.last, contains('Command not sent'));
      radio.gone = false;
      await leave(t);
    });
    testWidgets('a line that got stuck does not hold up the next connection', (t) async {
      await connect(t);
      radio.status(tower: false);
      radio.stuck = true;
      addTearDown(() => radio.stuck = false);
      unawaited(link.ask('id'));
      await t.pump(const Duration(seconds: 1));
      radio.stuck = false;
      await connect(t);
      radio.status(tower: false);
      final id = link.ask('id');
      await t.pump(const Duration(seconds: 1));
      expect(await id, contains('request code K7QF-2M9X'));
      await leave(t);
    });
    testWidgets('a network with hundreds of admins, and two questions at once', (t) async {
      net.more.addAll([for (var i = 0; i < 900; i++) 'net|person|${i.toRadixString(16).padLeft(32, '0')}|Admin $i|${PretendNet.id(PretendNet.lakes)}|CCCC-DDDD']);
      await connect(t);
      radio.status(tower: false);
      final all = Networks.instance.read(), secret = link.ask('network backup', secret: true), id = link.ask('id');
      await t.pump(const Duration(seconds: 1));
      expect(await all, isTrue);
      expect(Networks.instance.now!.members.where((m) => !m.tower).length, 902);
      expect(await secret, [PretendNet.backup]);
      expect(await id, contains('request code K7QF-2M9X'));
      expect(link.lines.join().contains('ab' * 64), isFalse);
      await leave(t);
    });
    testWidgets('someone asks to come in, and another network to join', (t) => open(t, const NetworksScreen(), 'net-asks', ready: ready, then: () async {
      await wait(t);
      await tap(t, find.text('Sam'));
      expect(find.textContaining('Code: K7QF-2M9X'), findsOneWidget);
      await tap(t, find.text('Yes, as a user'));
      await tap(t, find.text('Valley'));
      await tap(t, find.text('Yes, join our networks'));
      await tap(t, find.text('Mill tower'));
      await tap(t, find.text('Ask'));
      expect(net.heard, ['network allow K7QF-2M9X 1', 'net accept ${PretendNet.id('55')}', 'net ask ${PretendNet.id('44')}']);
      expect(asked, hasLength(3));
    }));

    // Ridge view was heard over HaLow and says where it is. Far ridge came over LoRa only.
    final far = Contact(key: key(77), name: 'Far ridge', kind: Kind.repeater, flags: 0x80, lat: 50.96, lon: -104.0, heard: seconds(ago(200)));
    void towers() {
      net.more.addAll([
        'net|spot|${PretendNet.id('44')}|Mill tower|${hex(key(78))}|51050000|-103960000|${seconds(ago(9))}',
        'net|spot|${PretendNet.id('66')}|Hidden|${hex(key(79))}|0|0|${seconds(ago(9))}',
        'net|spot|${PretendNet.id(PretendNet.lakes)}|Lake tower|${hex(key(80))}|51020000|-104110000|${seconds(ago(9))}',
      ]);
      radio.people.add(far);
      addTearDown(() => radio.people.remove(far));
    }
    const map = Scaffold(body: MapTab(ground: SizedBox.expand()));
    Future<void> look(WidgetTester t, String name) async {
      await t.enterText(find.byType(TextField).first, name);
      await wait(t, 1);
      await t.tap(find.widgetWithText(PanelRow, name));
      await wait(t);
    }
    for (final dark in [false, true]) {
      testWidgets('a tower of others on the map, and asking it to join, ${dark ? 'night' : 'day'}', (t) {
        towers();
        return open(t, map, 'map-towers${dark ? '-night' : ''}', ready: ready, dark: dark, then: () async {
          await wait(t);
          expect(find.text('Hidden'), findsNothing); // it doesn't say where it is
          await tap(t, find.text('Lake tower'));
          expect(find.text('Joined with yours.'), findsOneWidget);
          expect(find.text('Ask to join'), findsNothing);
          await look(t, 'Far ridge');
          expect(find.textContaining('heard over LoRa'), findsOneWidget);
          expect(find.widgetWithText(FilledButton, 'Settings'), findsNothing); // no repeater of MeshCore
          await look(t, 'Mill tower');
          expect(find.text('Another network. 3 networks, 3 towers and 5 people.'), findsOneWidget);
          await tap(t, find.text('Ask to join'));
          await tap(t, find.text('Ask'));
          expect(net.heard, ['net ask ${PretendNet.id('44')}']);
          expect(asked, hasLength(1));
          net.heard.clear();
          if (dark) return;
          net.more.add('net|ask|${PretendNet.id('44')}||out|${seconds(now)}');
          await Networks.instance.read();
          await wait(t, 1);
          expect(find.text('You asked. Waiting for them.'), findsOneWidget);
          net.more.removeLast();
          net.together = true;
          await Networks.instance.read();
          await wait(t, 1);
          expect(find.text('Start a vote'), findsOneWidget);
          net.together = false;
          net.owner = false;
          await Networks.instance.read();
          await wait(t, 1);
          expect(find.textContaining('The owner of your network can ask it'), findsOneWidget);
          net.owner = true;
          await Networks.instance.read();
          await wait(t, 1);
        });
      });
    }

    testWidgets('a tower among the contacts opens no repeater settings', (t) {
      towers();
      return open(t, shell(0), 'contacts-tower', ready: ready, then: () async {
        await wait(t);
        await tap(t, find.text('Far ridge'));
        expect(find.textContaining('heard over LoRa'), findsOneWidget);
        expect(find.byType(RemoteScreen), findsNothing);
      });
    });

    testWidgets('where a tower is', (t) {
      final said = <String>[];
      const place = MethodChannel('hopcell/place');
      m.setMockMethodCallHandler(place, (c) async => c.method == 'find' ? {'lat': 49.5, 'lon': -120.25, 'metres': 8.0, 'minutes': 0.0} : null);
      addTearDown(() => m.setMockMethodCallHandler(place, null));
      return open(t, DeviceScreen(name: 'Barn hill', ask: (line) async {
        said.add(line);
        return ['This tower doesn\'t say where it is.'];
      }), 'tower-place', ready: ready, then: () async {
        await tap(t, find.text('Place on the map'));
        expect(find.textContaining('It is not secret'), findsOneWidget);
        await tap(t, find.text('Where this phone is now'));
        expect(said, ['place', 'place 49.500000 -120.250000']);
        await wait(t, 6);
        await tap(t, find.text('Place on the map'));
        await tap(t, find.text('Type it'));
        await t.enterText(find.byType(TextField).last, '51.5, 200');
        await tap(t, find.text('Save'));
        expect(said.last, 'place');
        await wait(t, 6);
        await tap(t, find.text('Place on the map'));
        await tap(t, find.text('Type it'));
        await t.enterText(find.byType(TextField).last, '51.5, -103.25');
        await tap(t, find.text('Save'));
        expect(said.last, 'place 51.500000 -103.250000');
        await wait(t, 6);
        await tap(t, find.text('Place on the map'));
        await tap(t, find.text('Don\'t say where it is'));
        expect(said.last, 'place off');
      });
    });

    testWidgets('starting a vote about the limits', (t) => open(t, const NetworksScreen(), 'net-limits', ready: ready, then: () async {
      await wait(t);
      await tap(t, find.text('Limits'));
      await tap(t, find.text('15 seconds'));
      await tap(t, find.text('No files'));
      await tap(t, find.text('12 hours (now)'));
      await t.enterText(find.byType(TextField).last, 'Busy at night');
      await tap(t, find.text('Next'));
      expect(net.heard, ['net vote limits 15 0 12 Busy at night']);
    }));

    testWidgets('another network: only votes, and the end of the link', (t) => open(t, NetworkScreen(PretendNet.id(PretendNet.lakes)), 'net-other', ready: ready, then: () async {
      await wait(t);
      expect(find.text('Voted out'), findsOneWidget);
      expect(find.text('Barn hill'), findsNothing);
      await tap(t, find.text('Alex'));
      expect(find.text('Remove from my network'), findsNothing);
      await tap(t, find.text('Ban from the whole network, by a vote'));
      await t.enterText(find.byType(TextField).last, 'Spam');
      await tap(t, find.text('Next'));
      await tap(t, find.text('Old mill'));
      await tap(t, find.text('Start a vote to let it back in'));
      await t.enterText(find.byType(TextField).last, 'Fixed');
      await tap(t, find.text('Next'));
      await tap(t, find.text('End our link'));
      await tap(t, find.text('End it'));
      expect(net.heard, ['net vote ban ${PretendNet.id('b2')} Spam', 'net vote back ${PretendNet.id('a3')} Fixed', 'net end ${PretendNet.id(PretendNet.lakes)}']);
    }));

    testWidgets('your own network: removing without a vote', (t) => open(t, NetworkScreen(PretendNet.id(PretendNet.mine)), 'net-own', ready: ready, then: () async {
      await wait(t);
      await tap(t, find.text('Robin'));
      await tap(t, find.text('Remove from my network'));
      await t.enterText(find.byType(TextField).last, 'Moved away');
      await tap(t, find.text('Next'));
      await tap(t, find.text('Let someone back in'));
      await tap(t, find.text('Max'));
      expect(net.heard, ['network remove ${PretendNet.id('b1')} Moved away', 'network unban ${PretendNet.id('d1')} Allowed back']);
    }));

    testWidgets('two bans: our own towers at once, every tower by a vote', (t) => open(t, NetworkScreen(PretendNet.id(PretendNet.lakes)), 'net-bans', ready: ready, then: () async {
      await wait(t);
      await tap(t, find.text('Alex'));
      expect(find.text('Remove from my network'), findsNothing);
      await tap(t, find.text('Ban from our own towers, now'));
      await t.enterText(find.byType(TextField).last, 'Rude');
      await tap(t, find.text('Next'));
      expect(net.heard, ['network ban ${PretendNet.id('b2')} Rude']);
    }));

    testWidgets('three networks: an admin who isn\'t the owner starts votes, and sees how big the others are', (t) {
      net
        ..owner = false
        ..together = true;
      return open(t, const NetworksScreen(), 'net-together', ready: ready, then: () async {
        await wait(t);
        expect(find.text('Leave the joined networks'), findsNothing); // the owner's own choice
        await tap(t, find.text('Mill tower'));
        expect(find.textContaining('3 networks, 3 towers and 5 people'), findsWidgets);
        await tap(t, find.text('Start the vote'));
        await tap(t, find.text('Valley'));
        await tap(t, find.text('Start the vote'));
        await tap(t, find.text('Limits'));
        await tap(t, find.text('30 seconds'));
        await tap(t, find.text('25 KB'));
        await tap(t, find.text('6 hours'));
        await t.enterText(find.byType(TextField).last, 'Busy');
        await tap(t, find.text('Next'));
        expect(net.heard, ['net ask ${PretendNet.id('44')}', 'net accept ${PretendNet.id('55')}', 'net vote limits 30 25 6 Busy']);
        // Once it runs, the request leads to the vote.
        net.more.add('net|vote|${PretendNet.id('c3')}|7|Join with Valley (1 network, 2 towers and 4 people)||Pine Road|${seconds(ago(5))}|${seconds(now) + 4 * 86400}|1|0|4|2|0|can|');
        await tap(t, find.byTooltip('Look again'));
        await tap(t, find.text('Valley'));
        expect(find.text('Of 4 admins who may vote'), findsOneWidget);
        await tap(t, find.text('No'));
        expect(net.heard.last, 'net no ${PretendNet.id('c3')}');
      });
    });

    testWidgets('leaving needs no vote', (t) => open(t, const NetworksScreen(), 'net-leave', ready: ready, then: () async {
      await wait(t);
      await tap(t, find.text('Leave the joined networks'));
      await tap(t, find.text('Leave'));
      expect(net.heard, ['net leave']);
    }));

    testWidgets('making one', (t) {
      net.owner = false;
      return open(t, const NetworksScreen(), 'net-new', ready: ready, then: () async {
        await wait(t);
        expect(find.text('Mill tower'), findsNothing); // only an owner asks
        await tap(t, find.text('Make your own network'));
        await tap(t, find.text('Make my own'));
        await t.enterText(find.byType(TextField).last, 'Pine Road');
        await tap(t, find.text('Make it'));
        expect(net.heard, ['network new Pine Road']);
        expect(find.text('Keep a copy of its key'), findsOneWidget);
        await tap(t, find.text('Cancel'));
      });
    });

    const halow = 'OK: HaLow module. It works.', lora = 'LoRa board. It doesn\'t answer. Check its wires, its power and its pins.';
    const meter = 'OPTIONAL: Battery meter. Not set up. Choose its pins under Pins and sensors, or type: device battery <pin>. Without it, a tower on a battery can\'t save power when it runs low. On wall power you don\'t need it.';
    for (final dark in [false, true]) {
      testWidgets('a board says what it lacks before it becomes a tower, ${dark ? 'night' : 'day'}', (t) {
        radio.roles.clear();
        radio.parts = ['MISSING: $lora', halow, meter];
        return open(t, const AccessScreen(), 'role-missing${dark ? '-night' : ''}', ready: ready, dark: dark, then: () async {
          await t.scrollUntilVisible(find.text('Turn it into a tower'), 200, scrollable: find.byType(Scrollable).first);
          await tap(t, find.text('Turn it into a tower'));
          expect(radio.roles, ['role tower check']);
          expect(find.text('This board can\'t work as a tower yet.'), findsOneWidget);
          for (final s in ['Missing', 'LoRa board', 'Good to have', 'Battery meter', 'Ready', 'HaLow module']) {
            expect(find.text(s), findsOneWidget);
          }
          await tap(t, find.text('Cancel'));
          expect(radio.roles, ['role tower check']); // nothing changed, and no restart
          await tap(t, find.text('Turn it into a tower'));
          await tap(t, find.text('Switch anyway'));
          expect(radio.roles.skip(2), ['role tower anyway', 'restart']);
          await wait(t, 6); // the message at the bottom is gone
          radio.roles.clear();
          radio.parts = [halow, 'OK: LoRa board. It works.'];
          await tap(t, find.text('Turn it into a tower'));
          expect(find.text('This board has what a tower needs.'), findsOneWidget);
          await tap(t, find.text('Cancel'));
          radio.parts = const []; // older firmware
          await tap(t, find.text('Turn it into a tower'));
          expect(find.textContaining('can\'t check its parts'), findsOneWidget);
          await tap(t, find.text('Cancel'));
          expect(radio.roles, ['role tower check', 'role tower check']);
          radio.parts = ['MISSING: $lora', halow, meter]; // for the picture
          await tap(t, find.text('Turn it into a tower'));
        });
      });
    }

    testWidgets('a tower comes onto it, and its key stays out of every list', (t) => open(t, const AccessScreen(), 'net-tower', ready: () => radio.say([0xD0, 1, 2 | 8 | 16 | 64, 0xFF, 87, ...le32(netFirmware), 0xA0, 0x0F, 0, 0, 0]), then: () async {
      await tap(t, find.text('Put it on my network'));
      expect(Networks.instance.tower?.key, 'e1' * 32);
      expect(Networks.instance.tower?.hardware, 'f2' * 6);
      radio.status(tower: false);
      unawaited(pages.currentState!.push(MaterialPageRoute<void>(builder: (_) => const NetworksScreen())));
      await wait(t);
      await tap(t, find.text('Put it on your network'));
      await t.enterText(find.byType(TextField).last, 'Dam');
      await tap(t, find.text('Next'));
      expect(net.heard, ['network tower ${'e1' * 32} ${'f2' * 6} Dam']);
      expect(find.text('Its key is ready'), findsOneWidget);
      await t.pageBack();
      await wait(t);
      radio.say([0xD0, 1, 2 | 8 | 16 | 64, 0xFF, 87, ...le32(netFirmware), 0xA0, 0x0F, 0, 0, 0]);
      await wait(t);
      await tap(t, find.text('Finish: put it on my network'));
      expect(Networks.instance.setup, isNull);
      expect(link.lines.join().contains('08' * 32), isFalse);
      expect(link.events.join().contains('08' * 32), isFalse);
    }));

    testWidgets('it is read once connected, its limits count, and news shows once', (t) async {
      final told = <String>[];
      final before = Networks.instance.onNews;
      Networks.instance.onNews = told.add;
      await connect(t);
      radio.status(tower: false);
      await wait(t, 9);
      expect(Networks.instance.now?.name, 'Pine Road');
      expect((link.voiceMost, link.fileMost), (10, 50 * 1024));
      expect(Networks.instance.channel, 37);
      expect(keepsOwn(37), '');
      expect(keepsOwn(44), contains('voted for channel 37'));
      expect(await link.sendFile(9, null, 'big.bin', Uint8List(60 * 1024)), isNotNull);
      radio.text(0xD1, 'news|Valley asks to join your networks.');
      await wait(t, 4);
      expect(told, ['Valley asks to join your networks.']);
      expect(Networks.instance.news.single.$2, told.single);
      expect(link.lines.any((l) => l.startsWith('news|')), isFalse);
      Networks.instance.onNews = before;
      await leave(t);
      expect(Networks.instance.now, isNull);
      expect((link.voiceMost, link.fileMost), (30, maxFile));
      expect(Networks.instance.channel, 37); // a tower's owner is still warned
      forget();
    });

    test('the size of a network nearby, and whether joining needs a vote', () {
      expect(NetReport.read(net.report)!.near.first.$4, '3 networks, 3 towers and 5 people');
      net.together = true;
      expect(NetReport.read(net.report)!.together, isTrue);
    });

    test('half a report is not believed, and a damaged line is left out', () {
      net.whole = false;
      expect(NetReport.read(net.report), isNull);
      net.whole = true;
      net.more.addAll(['net|vote|x', 'net|me', 'net|limits|a|b|c', 'net|new thing|1']);
      final r = NetReport.read(net.report)!;
      expect(r.votes, hasLength(2));
      expect(r.limits, (10, 50, 12));
      expect(NetReport.read(['net|none'])!.made, isFalse);
      expect(NetReport.read([]), isNull);
    });

    test('a saved key, from the app or the computer', () {
      final app = PretendNet.backup.split('|').skip(1).join('\n');
      expect(restoreLine(app), 'network restore winternet-owner-1 ${'ab' * 64} ${'cd' * 32} Pine Road');
      expect(restoreLine('winternet-owner-1\r\n${'ab' * 64}\r\n${'cd' * 32}\r\n'), endsWith(' My network'));
      expect(restoreLine('winternet-owner-1\n${'ab' * 63}\n${'cd' * 32}'), isNull);
      expect(restoreLine('hello'), isNull);
    });

    test('time left in words', () {
      expect(timeLeft(now.add(const Duration(days: 5)), now), '5 days left');
      expect(timeLeft(now.add(const Duration(hours: 30)), now), '30 hours left');
      expect(timeLeft(now.add(const Duration(seconds: 20)), now), '1 minute left');
      expect(timeLeft(now.subtract(const Duration(seconds: 1)), now), 'ending now');
    });
  });
  testWidgets('damaged frames are ignored', (t) async {
    await connect(t);
    for (final code in [for (var i = 0; i < 0x20; i++) i, for (var i = 0x80; i < 0x92; i++) i, for (var i = 0xC0; i < 0xF0; i++) i]) {
      for (var n = 0; n < 60; n++) {
        radio.say([code, ...List.filled(n, n * 7 & 255)]);
      }
    }
    await leave(t);
    forget();
  });
}
