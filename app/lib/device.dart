// Everything else that a HopCell radio or tower can be set to.
import 'dart:async';

import 'package:flutter/material.dart';

import 'boxes.dart';
import 'channels.dart';
import 'home.dart';
import 'link.dart';
import 'look.dart';
import 'networks.dart';
import 'place.dart';
import 'radio/frames.dart';
import 'screens.dart';
import 'settings.dart';

final _link = HopCellLink.instance;
final _radio = _link.radio;

class DeviceScreen extends StatelessWidget {
  /// One of your own repeaters, by its name and a way to ask it. Without them: the connected radio.
  final String? name;
  final Ask? ask;
  const DeviceScreen({super.key, this.name, this.ask});

  Future<List<String>> _said(String line) async {
    try {
      return await (ask ?? _link.ask)(line);
    } on BoxProblem catch (e) {
      return [e.words];
    }
  }

  Future<void> _run(BuildContext context, String line) => runAndShow(context, line, ask: ask);

  /// Shows everything it answers, not only one line.
  Future<void> _show(BuildContext context, String title, String line) async {
    final said = await _said(line);
    if (!context.mounted) return;
    await showDialog<void>(
      context: context,
      builder: (d) => AlertDialog(
        title: Text(title),
        content: SingleChildScrollView(child: SelectableText(said.isEmpty ? 'No answer from the radio.' : said.map((x) => x.trim().replaceAll(RegExp(' {2,}'), '  ')).join('\n'))),
        actions: [TextButton(onPressed: () => Navigator.pop(d), child: const Text('Close'))],
      ),
    );
  }

  Future<void> _pick(BuildContext context, String title, Map<String, String> all, String Function(String) line, {String? about}) async {
    final v = await showModalBottomSheet<String>(
      context: context,
      showDragHandle: true,
      isScrollControlled: true,
      builder: (c) => SafeArea(
        child: ConstrainedBox(
          constraints: BoxConstraints(maxHeight: MediaQuery.sizeOf(c).height * .7),
          child: ListView(shrinkWrap: true, children: [
            Padding(padding: const EdgeInsets.fromLTRB(16, 0, 16, 8), child: Text(title, style: smallTitle(c))),
            if (about != null) Padding(padding: const EdgeInsets.fromLTRB(16, 0, 16, 8), child: Text(about, style: softText(c, 15.5))),
            for (final e in all.entries) ListTile(title: Text(e.value), onTap: () => Navigator.pop(c, e.key)),
          ]),
        ),
      ),
    );
    if (v != null && context.mounted) await _run(context, line(v));
  }

  Future<void> _type(BuildContext context, String title, String hint, bool Function(String) good, String Function(String) line) async {
    final v = await askText(context, title, hint: hint);
    if (v == null || !context.mounted) return;
    if (!good(v)) return say(context, 'Type $hint.');
    await _run(context, line(v));
  }

  /// A tower with a place is on the map of everyone who hears it.
  Future<void> _place(BuildContext context) async {
    final now = await _said('place');
    if (!context.mounted) return;
    final v = await showModalBottomSheet<String>(context: context, showDragHandle: true, builder: (c) => SafeArea(child: Column(mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.start, children: [
      Padding(padding: const EdgeInsets.fromLTRB(16, 0, 16, 8), child: Text('${now.join(' ')}\n\nWith a place, it shows on the map of everyone who hears it, so that they can ask to join. It is not secret.', style: softText(c, 15.5))),
      ListTile(leading: const Icon(Icons.my_location), title: const Text('Where this phone is now'), subtitle: const Text('Stand beside the tower'), onTap: () => Navigator.pop(c, 'here')),
      ListTile(leading: const Icon(Icons.edit_location_alt_outlined), title: const Text('Type it'), onTap: () => Navigator.pop(c, 'type')),
      ListTile(leading: const Icon(Icons.location_off_outlined), title: const Text('Don\'t say where it is'), onTap: () => Navigator.pop(c, 'off')),
    ])));
    if (v == null || !context.mounted) return;
    if (v == 'off') return _run(context, 'place off');
    if (v == 'here') {
      say(context, 'Finding your place...');
      final p = await findPlace();
      if (!context.mounted) return;
      if (p == null || !p.fresh) return say(context, 'The phone doesn\'t know where it is. Go outside and try again, or type it.');
      return _run(context, 'place ${p.lat.toStringAsFixed(6)} ${p.lon.toStringAsFixed(6)}');
    }
    final typed = await askText(context, 'Latitude, longitude', hint: '51.08, -103.9');
    if (typed == null || !context.mounted) return;
    final n = typed.split(RegExp(r'[,\s]+')).where((x) => x.isNotEmpty).map(double.tryParse).toList();
    if (n.length != 2 || n.contains(null) || n[0]!.abs() > 90 || n[1]!.abs() > 180) return say(context, 'Type two numbers, like 51.08, -103.9.');
    await _run(context, 'place ${n[0]!.toStringAsFixed(6)} ${n[1]!.toStringAsFixed(6)}');
  }

  static bool _between(String v, int least, int most) {
    final n = int.tryParse(v);
    return n != null && n >= least && n <= most;
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: everything(),
    builder: (context, _) {
      final s = _link.status, tower = ask != null || (s?.isTower ?? false);
      Widget row(String t, String about, Future<void> Function() f) => ListTile(title: Text(t, style: rowTitle(context)), subtitle: Text(about, style: softText(context)), onTap: () => unawaited(f()));
      return Scaffold(
        appBar: AppBar(title: Text(name ?? (tower ? 'All tower settings' : 'All radio settings'))),
        body: SafeArea(
          child: ListView(
            padding: const EdgeInsets.only(bottom: 24),
            children: !_radio.isOn || s == null
                ? [Padding(padding: const EdgeInsets.all(16), child: Text('Connect your radio first.', style: softText(context, 16)))]
                : [
                    Panel(children: [
                      if (tower) ...[
                        row('HaLow channel', 'Linked towers need the same one', () => _pick(context, 'HaLow channel', {'44': '44, 8 MHz wide', for (final c in [37, 39, 41, 43, 45, 47, 49]) '$c': '$c, 1 MHz wide'}, (v) => 'channel $v', about: Networks.instance.channel == 0 ? null : keepsOwn(0).trim())),
                        row('LoRa', 'Frequency, speed and power', () async {
                          final now = await _said('lora');
                          final n = RegExp(r'\d+').allMatches(now.join(' ')).map((m) => m[0]).take(5).join(' ');
                          if (!context.mounted) return;
                          final v = await askText(context, 'kHz, bandwidth in Hz, spreading, coding, dBm', start: n);
                          if (v != null && v.isNotEmpty && context.mounted) await _run(context, 'lora ${v.replaceAll(',', ' ')}');
                        }),
                        row('Joined networks', 'Take this tower out, or put it back in. No vote', () async {
                          final v = await showModalBottomSheet<String>(context: context, showDragHandle: true, builder: (c) => SafeArea(child: Column(mainAxisSize: MainAxisSize.min, children: [
                            ListTile(title: const Text('In'), subtitle: const Text('It works together with the towers of joined networks'), onTap: () => Navigator.pop(c, 'off')),
                            ListTile(title: const Text('Out'), subtitle: const Text('It serves only your own network'), onTap: () => Navigator.pop(c, 'on')),
                          ])));
                          if (v == null || !context.mounted) return;
                          final you = await itIsYou(v == 'on' ? 'Take the tower out' : 'Put the tower back in');
                          if (!context.mounted) return;
                          if (you == null) return say(context, 'Set a screen lock on this phone first.');
                          if (you) await _run(context, 'alone $v');
                        }),
                        row('Signal map', 'What everyone recorded. Off: it is removed from this tower', () => _pick(context, 'Signal map', onOffWords, (v) => 'map $v')),
                        row('Neighbours\' boxes', 'Calls, backups and libraries between homes. Messages go first', () => _pick(context, 'Carry them on this tower', onOffWords, (v) => 'neighbours $v')),
                        row('Place on the map', 'So that others see it and can ask to join', () => _place(context)),
                        row('Battery level', 'If nothing measures it. A low battery switches HaLow off', () => _type(context, 'Battery level (%)', '0 to 100', (v) => _between(v, 0, 100), (v) => 'battery $v')),
                      ] else ...[
                        row('Talk button sends to', 'The button on the radio itself', () => _pick(context, 'Talk button sends to', {
                          'Public': 'Public',
                          for (final c in _radio.channels) if (ofHopCell(c) && !openToAll(c)) c.name: c.name,
                          for (final c in _radio.contacts) if (c.kind == Kind.person) c.name: c.name,
                        }, (v) => 'talk $v')),
                        row('Packets to a hub on the USB cable', 'Everything it hears over LoRa, still locked', () => _pick(context, 'Packets to a hub', onOffWords, (v) => 'packets $v')),
                      ],
                      row('Bluetooth code', 'Changes after a restart', () => _type(context, 'Bluetooth code', '6 digits, not starting with 0', (v) => _between(v, 100000, 999999), (v) => 'pin $v')),
                      row('Automatic updates', 'Off: a tower asks its owner first', () => _pick(context, 'Automatic updates', onOffWords, (v) => 'updates $v')),
                      row('Set its clock from this phone', 'Only if it is wrong', () => _run(context, 'time ${DateTime.now().millisecondsSinceEpoch ~/ 1000}')),
                    ]),
                    if (!tower && s.level == 5) ...[
                      const SizedBox(height: 14),
                      Panel(children: [
                        row('I am helping', 'Tells the person who called for help', () => _run(context, 'helping')),
                        row('Open an emergency', 'Lets admins speak live to everyone', () async {
                          if (await sure(context, 'Open an emergency?', 'Everyone on the network is told. This does not call 911.', 'Open it') && context.mounted) await _run(context, 'emergency open');
                        }),
                        row('Close the emergency', 'Ends live voice', () => _run(context, 'emergency close')),
                      ]),
                    ],
                    const SizedBox(height: 14),
                    Panel(children: [
                      row('Status', 'Radio, clock, firmware and network', () => _show(context, 'Status', 'status')),
                      row('Its numbers', 'Key, hardware ID and code', () => _show(context, 'Its numbers', 'id')),
                      row('Sensors', 'What they measure now', () => _show(context, 'Sensors', 'sensors')),
                      row('What it hears', 'Every radio and tower, with its signal', () => _show(context, 'What it hears', 'signals')),
                      if (tower) ...[
                        row('People', 'Who is here, and who is away', () => _show(context, 'People', 'people')),
                        row('Log', 'What happened on this tower', () => _show(context, 'Log', 'log')),
                        row('Restart the tower', 'It is away for a few seconds', () async {
                          if (await sure(context, 'Restart the tower?', 'It is away for a few seconds.', 'Restart')) ask == null ? await _link.command('restart') : unawaited(_said('restart'));
                        }),
                      ],
                    ]),
                  ],
          ),
        ),
      );
    },
  );
}

const onOffWords = {'on': 'On', 'off': 'Off'};
