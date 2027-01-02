// Settings > Home Wi-Fi: makes the connected radio the one that everyone in the house uses.
import 'dart:async';

import 'package:flutter/material.dart';

import 'home.dart';
import 'link.dart';
import 'look.dart';
import 'settings.dart';
import 'yourbook_link.dart';

final _link = HopCellLink.instance;
final _radio = _link.radio;

/// The first firmware that can be a home radio.
const homeFirmware = 2026122703;

class HomeRadioScreen extends StatefulWidget {
  const HomeRadioScreen({super.key});
  @override
  State<HomeRadioScreen> createState() => _HomeRadioScreenState();
}

class _HomeRadioScreenState extends State<HomeRadioScreen> {
  final _name = TextEditingController(), _password = TextEditingController();
  bool _read = false, _on = false, _busy = false;
  String _address = '', _had = '';
  int _people = 0;
  Timer? _again;

  bool get _works => _radio.isOn && _link.isHopCell && (_link.status?.version ?? 0) >= homeFirmware;

  @override
  void initState() {
    super.initState();
    unawaited(_look());
    // Until it has an address: connecting to a router takes a moment.
    _again = Timer.periodic(const Duration(seconds: 4), (_) {
      if ((_on || !_read) && !_busy) unawaited(_look());
    });
  }

  @override
  void dispose() {
    _again?.cancel();
    _name.dispose();
    _password.dispose();
    super.dispose();
  }

  /// "wifi|1|192.168.1.7|2|The name": the name comes last, because it can hold anything.
  Future<void> _look() async {
    if (!_works) return;
    final said = (await _link.ask('wifi show')).where((x) => x.startsWith('wifi|')).firstOrNull;
    if (!mounted || said == null) return;
    final p = said.split('|');
    if (p.length < 5) return;
    setState(() {
      _on = p[1] == '1';
      _address = p[2];
      _people = int.tryParse(p[3]) ?? 0;
      _had = p.sublist(4).join('|');
      if (!_read) _name.text = _had;
      _read = true;
    });
  }

  Future<bool> _tell(String line) async {
    final said = await _link.ask(line, secret: true); // not in the command line's list
    if (said.contains('Saved.')) return true;
    if (mounted) say(context, said.isEmpty ? 'No answer from the radio.' : said.join('\n'));
    return false;
  }

  Future<void> _set(bool on) async {
    setState(() => _busy = true);
    try {
      if (on) {
        // In quotes, so that a space at the end counts.
        if (_name.text != _had && !await _tell('wifi name "${_name.text}"')) return;
        if ((_name.text != _had || _password.text.isNotEmpty) && !await _tell('wifi password "${_password.text}"')) return;
      }
      if (await _tell(on ? 'wifi on' : 'wifi off')) _password.clear();
    } finally {
      if (mounted) setState(() => _busy = false);
      await _look();
    }
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: everything(),
    builder: (context, _) {
      final l = Look.of(context);
      Widget words(String s) => Padding(padding: const EdgeInsets.fromLTRB(16, 0, 16, 16), child: Text(s, style: softText(context, 15.5)));
      return Scaffold(
        appBar: AppBar(title: const Text('Home Wi-Fi')),
        body: SafeArea(
          child: ListView(
            padding: const EdgeInsets.fromLTRB(0, 8, 0, 24),
            children: [
              words('Everyone in the house can use this one radio over your home\'s Wi-Fi, each with their own name and their own key. Bluetooth and the USB cable still work as before.'),
              if (!_works)
                words(!_radio.isOn ? 'Connect your radio first.' : 'This radio needs firmware ${firmwareName(homeFirmware)} or newer. See Updates.')
              else ...[
                Panel(children: [
                  Padding(
                    padding: const EdgeInsets.fromLTRB(16, 14, 16, 14),
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        TextField(controller: _name, maxLength: 32, enabled: !_busy, decoration: const InputDecoration(labelText: 'Name of your Wi-Fi', counterText: '')),
                        const SizedBox(height: 12),
                        TextField(controller: _password, maxLength: 63, obscureText: true, enabled: !_busy, decoration: InputDecoration(labelText: 'Wi-Fi password', hintText: _had.isEmpty ? null : 'Saved. Type it only to change it', counterText: '')),
                        const SizedBox(height: 14),
                        FilledButton(onPressed: _busy || !_read ? null : () => unawaited(_set(true)), child: Text(_on ? 'Save' : 'Turn on')),
                        if (_on) Padding(padding: const EdgeInsets.only(top: 8), child: OutlinedButton(onPressed: _busy ? null : () => unawaited(_set(false)), child: const Text('Turn off'))),
                      ],
                    ),
                  ),
                ]),
                const SizedBox(height: 14),
                Panel(children: [
                  PanelRow(
                    explains: true,
                    leading: Icon(!_on ? Icons.wifi_off : _address.isEmpty ? Icons.wifi_find : Icons.wifi, color: _on && _address.isNotEmpty ? l.ok : l.soft),
                    title: !_read ? 'Asking the radio...' : !_on ? 'Off' : _address.isEmpty ? 'Not on your Wi-Fi yet' : 'On your Wi-Fi, at $_address',
                    about: !_on || !_read ? 'Your radio stays off your home network.' : _address.isEmpty ? 'If this stays, check the name and password. It needs 2.4 GHz Wi-Fi.' : _people == 1 ? '1 person connected now' : '$_people people connected now',
                  ),
                ]),
                if (_on && _link.status!.version >= neighbourFirmware) ...[
                  const SizedBox(height: 14),
                  Panel(children: [
                    PanelRow(
                      leading: Icon(Icons.other_houses_outlined, color: l.ink),
                      title: 'YourBook link',
                      about: 'Calls and backups with a neighbour\'s box',
                      trailing: Icon(Icons.chevron_right, color: l.soft),
                      onTap: () => goTo(context, const YourBookLinkScreen()),
                    ),
                  ]),
                ],
                const SizedBox(height: 16),
                words('On the other phones: install HopCell, and on the first screen press Home Wi-Fi. Each person picks a name and asks for a key, and an admin says yes to each one. The admin sees that they come through your radio. Up to 8 people at a time.\n\nOnly devices on your own Wi-Fi can use it, and it never uses the internet. You can\'t read what the others write. If a person is banned, the others stay. If your radio is banned, everyone behind it is cut off.'),
              ],
            ],
          ),
        ),
      );
    },
  );
}
