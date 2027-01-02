// Settings > Home Wi-Fi > Neighbours: the boxes of two neighbours, such as YourBook boxes, reach each other through
// their home radios and the towers between them. HaLow only. See core/include/hopcell/neighbour.h.
//
// Linking goes with QR codes: the box shows one, and this app scans it and gives its code to the radio. Two boxes whose
// people become friends add each other's radio by themselves. The rest here is for when that can't be done.
//
// For whoever changes this: the code lets a box use this radio, so it is asked for as a secret. That keeps it out of
// the command list and the bug report.
import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'cards.dart';
import 'home.dart';
import 'link.dart';
import 'look.dart';
import 'radio/frames.dart';
import 'radio/radio.dart';
import 'settings.dart';

final _link = HopCellLink.instance;
final _radio = _link.radio;

/// The first firmware that has it.
const neighbourFirmware = 2027010101;

/// What the radio says about a neighbour: Neighbours::State.
const neighbourWords = ['Waiting. They have to add you too, and their box has to be on', 'Connected', 'A tower between you doesn\'t carry this. Its owner can turn it on', 'The tower is saving power, or there is an emergency', 'Out of reach of your tower'];

/// The code in the QR code that a box shows, or null. YourBook makes it in src/neighbour/neighbour.go.
String? boxCode(String s) {
  final u = Uri.tryParse(s.trim());
  if (u == null || u.scheme != 'hopcell' || u.host != 'box') return null;
  return RegExp(r'^/([0-9A-HJKMNP-TV-Z]{16})$').firstMatch(u.path)?.group(1);
}

class Neighbour {
  final String id, name;
  final int state;
  const Neighbour(this.id, this.name, this.state);
}

/// The answer to "neighbours show". A name comes last, because it can hold anything.
class NeighbourLink {
  final bool on, box;
  final String code;
  final List<Neighbour> people;
  const NeighbourLink(this.on, this.box, this.code, this.people);

  static NeighbourLink? read(List<String> said) {
    final first = said.where((x) => x.startsWith('neighbours|')).firstOrNull?.split('|');
    if (first == null || first.length < 4) return null;
    return NeighbourLink(first[1] == '1', first[2] == '1', first[3], [
      for (final p in said.where((x) => x.startsWith('neighbour|')).map((x) => x.split('|')))
        if (p.length >= 4) Neighbour(p[1], p.sublist(3).join('|'), (int.tryParse(p[2]) ?? 0).clamp(0, neighbourWords.length - 1)),
    ]);
  }
}

class NeighboursScreen extends StatefulWidget {
  const NeighboursScreen({super.key});
  @override
  State<NeighboursScreen> createState() => _NeighboursScreenState();
}

class _NeighboursScreenState extends State<NeighboursScreen> {
  NeighbourLink? _now;
  bool _busy = false;
  Timer? _again;

  @override
  void initState() {
    super.initState();
    unawaited(_look());
    _again = Timer.periodic(const Duration(seconds: 5), (_) {
      if (!_busy) unawaited(_look());
    });
  }

  @override
  void dispose() {
    _again?.cancel();
    super.dispose();
  }

  Future<void> _look() async {
    final now = NeighbourLink.read(await _link.ask('neighbours show', secret: true));
    if (mounted && now != null) setState(() => _now = now);
  }

  Future<void> _tell(String line) async {
    setState(() => _busy = true);
    try {
      final said = await _link.ask(line, secret: true);
      if (mounted && !said.any((x) => x.startsWith('Saved.'))) say(context, said.isEmpty ? 'No answer from the radio.' : said.join('\n'));
    } finally {
      if (mounted) setState(() => _busy = false);
      await _look();
    }
  }

  Future<void> _scan() async {
    final v = await Navigator.of(context).push(MaterialPageRoute<String>(builder: (_) => ScanScreen(takes: (s) => boxCode(s) != null)));
    final code = v == null ? null : boxCode(v);
    if (code != null && mounted) await _tell('neighbours use $code');
  }

  /// People on the network whose name this phone knows.
  List<Contact> get _others {
    final have = {for (final p in _now!.people) p.name};
    return [for (final c in _radio.contacts) if (c.kind == Kind.person && _link.people.containsKey(hex(c.key)) && !have.contains(c.name)) c];
  }

  Future<void> _add() async {
    final all = _others;
    if (all.isEmpty) return say(context, 'Nobody to add yet. Your neighbour needs a HopCell radio on the same network.');
    final who = await showModalBottomSheet<Contact>(
      context: context,
      showDragHandle: true,
      builder: (c) => SafeArea(child: ListView(shrinkWrap: true, children: [for (final p in all) ListTile(leading: const Icon(Icons.person_outline), title: Text(p.name), onTap: () => Navigator.pop(c, p))])),
    );
    if (who != null && mounted) await _tell('neighbours add ${hex(who.key)}');
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: everything(),
    builder: (context, _) {
      final l = Look.of(context), now = _radio.isOn ? _now : null;
      Widget words(String s) => Padding(padding: const EdgeInsets.fromLTRB(16, 0, 16, 16), child: Text(s, style: softText(context, 15.5)));
      return Scaffold(
        appBar: AppBar(title: const Text('Neighbours')),
        body: SafeArea(
          child: ListView(
            padding: const EdgeInsets.fromLTRB(0, 8, 0, 24),
            children: [
              words('If you and a neighbour both have a YourBook box, they can reach each other through your radios, without the internet: calls, backups and your shared library.'),
              if (now == null)
                words(_radio.isOn ? 'Asking the radio...' : 'Connect your radio first.')
              else if (!now.on)
                Padding(
                  padding: const EdgeInsets.symmetric(horizontal: 16),
                  child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
                    Text('In YourBook, open Hardware and press Link my HopCell radio. Then scan the picture it shows.', style: softText(context, 15.5)),
                    const SizedBox(height: 14),
                    FilledButton.icon(onPressed: _busy ? null : () => unawaited(_scan()), icon: const Icon(Icons.qr_code_scanner), label: const Text('Scan the picture')),
                    TextButton(onPressed: _busy ? null : () => unawaited(_tell('neighbours on')), child: const Text('Get a code to type instead')),
                  ]),
                )
              else ...[
                Panel(children: [
                  PanelRow(
                    explains: true,
                    leading: Icon(now.box ? Icons.check_circle : Icons.link, color: now.box ? l.ok : l.soft),
                    title: now.box ? 'Your box is connected' : 'Waiting for your box',
                    about: now.box ? 'It uses this radio over your Wi-Fi' : 'Scan its picture, or type this into it: ${now.code}',
                    trailing: now.box ? null : IconButton(tooltip: 'Copy the code', icon: const Icon(Icons.copy), onPressed: () => unawaited(Clipboard.setData(ClipboardData(text: now.code)))),
                  ),
                ]),
                if (!now.box)
                  Padding(padding: const EdgeInsets.fromLTRB(16, 12, 16, 0), child: FilledButton.icon(onPressed: _busy ? null : () => unawaited(_scan()), icon: const Icon(Icons.qr_code_scanner), label: const Text('Scan the picture in YourBook'))),
                const SizedBox(height: 14),
                Panel(children: [
                  for (final p in now.people)
                    PanelRow(
                      explains: true,
                      leading: Icon(Icons.home_outlined, color: p.state == 1 ? l.ok : l.soft),
                      title: p.name,
                      about: neighbourWords[p.state],
                      trailing: IconButton(
                        tooltip: 'Remove ${p.name}',
                        icon: const Icon(Icons.close),
                        onPressed: _busy
                            ? null
                            : () async {
                                if (await sure(context, 'Remove ${p.name}?', 'Your boxes can\'t reach each other through your radios any more.', 'Remove') && mounted) await _tell('neighbours remove ${p.id}');
                              },
                      ),
                    ),
                  if (now.people.length < 8) PanelRow(leading: Icon(Icons.add, color: l.ink), title: 'Add a neighbour by hand', onTap: _busy ? null : () => unawaited(_add())),
                ]),
                const SizedBox(height: 16),
                words('Friends in YourBook are added by themselves, when both of you have a radio. Anyone you add by hand has to add you too. The owner of each tower between you has to turn it on, under All tower settings.\n\nIt goes over HaLow only, never over LoRa. Everybody\'s messages go first, and it stops in an emergency. What the boxes send is locked before it gets here.'),
                Padding(
                  padding: const EdgeInsets.symmetric(horizontal: 16),
                  child: Wrap(spacing: 12, runSpacing: 8, children: [
                    OutlinedButton(onPressed: _busy ? null : () => unawaited(_tell('neighbours off')), child: const Text('Turn off')),
                    TextButton(
                      onPressed: _busy
                          ? null
                          : () async {
                              if (await sure(context, 'Make a new code?', 'The old one stops working, and your box has to be linked again.', 'Make it') && mounted) await _tell('neighbours code');
                            },
                      child: const Text('New code'),
                    ),
                  ]),
                ),
              ],
            ],
          ),
        ),
      );
    },
  );
}
