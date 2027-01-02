// Sharing contacts and channels: QR codes and links.
import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:mobile_scanner/mobile_scanner.dart';
import 'package:qr_flutter/qr_flutter.dart';

import 'home.dart';
import 'link.dart';
import 'look.dart';
import 'radio/frames.dart';
import 'screens.dart';
import 'settings.dart';

final _radio = HopCellLink.instance.radio;

class CardScreen extends StatelessWidget {
  final String title, link, about;
  const CardScreen({super.key, required this.title, required this.link, required this.about});
  @override
  Widget build(BuildContext context) => Scaffold(
    appBar: AppBar(title: Text(title)),
    body: SafeArea(
      child: ListView(
        padding: const EdgeInsets.all(24),
        children: [
          Center(
            child: Container(
              padding: const EdgeInsets.all(12),
              decoration: BoxDecoration(color: Colors.white, borderRadius: BorderRadius.circular(16)),
              child: QrImageView(data: link, size: 270, semanticsLabel: 'QR code'),
            ),
          ),
          const SizedBox(height: 16),
          Text(about, textAlign: TextAlign.center, style: softText(context, 16)),
          const SizedBox(height: 16),
          OutlinedButton.icon(
            onPressed: () async {
              await Clipboard.setData(ClipboardData(text: link));
              if (context.mounted) say(context, 'Link copied.');
            },
            icon: const Icon(Icons.copy),
            label: const Text('Copy the link'),
          ),
        ],
      ),
    ),
  );
}

Future<void> showMyCard(BuildContext context) async {
  final me = _radio.self;
  if (me == null) return;
  goTo(context, CardScreen(title: me.name, link: Contact(key: me.key, name: me.name).link, about: 'Others scan this to add you.'));
}

Future<void> pasteCard(BuildContext context) async {
  final copied = (await Clipboard.getData(Clipboard.kTextPlain))?.text?.trim() ?? '';
  if (!context.mounted) return;
  final v = await askText(context, 'Link or key', start: ShareCard.read(copied) == null ? '' : copied, button: 'Add');
  if (v != null && v.isNotEmpty && context.mounted) await _add(context, v);
}

Future<void> scanCard(BuildContext context) async {
  final v = await Navigator.of(context).push(MaterialPageRoute<String>(builder: (_) => const ScanScreen()));
  if (v != null && context.mounted) await _add(context, v);
}

Future<void> _add(BuildContext context, String text) async {
  var card = ShareCard.read(text);
  if (card == null) return say(context, 'That is not a contact or a channel.');
  if (card is ContactCard && card.name.isEmpty) {
    final name = await askText(context, 'Their name', max: 31, button: 'Add');
    if (name == null || name.isEmpty || !context.mounted) return;
    card = ContactCard(card.key, name, card.kind);
  }
  final what = switch (card) { ContactCard(:final name) => name, ChannelCard(:final name) => name, SignedCard() => 'The contact' };
  final c = card;
  await attempt(context, () => _radio.add(c), done: '$what is added.');
}

class ScanScreen extends StatefulWidget {
  /// Which codes it takes. It looks on past any other.
  final bool Function(String) takes;
  const ScanScreen({super.key, this.takes = _isCard});
  static bool _isCard(String s) => ShareCard.read(s) != null;
  @override
  State<ScanScreen> createState() => _ScanScreenState();
}

class _ScanScreenState extends State<ScanScreen> {
  final _camera = MobileScannerController(formats: const [BarcodeFormat.qrCode]);
  bool _done = false;

  @override
  void dispose() {
    unawaited(_camera.dispose());
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => Scaffold(
    appBar: AppBar(title: const Text('Scan a QR code')),
    body: MobileScanner(
      controller: _camera,
      onDetect: (found) {
        final v = found.barcodes.map((b) => b.rawValue).whereType<String>().where(widget.takes).firstOrNull;
        if (v == null || _done) return;
        _done = true;
        Navigator.pop(context, v);
      },
      errorBuilder: (context, _) => Center(child: Padding(padding: const EdgeInsets.all(32), child: Text('The camera can\'t be used. Allow it in the phone\'s settings, or paste the link instead.', textAlign: TextAlign.center, style: softText(context, 16)))),
    ),
  );
}
