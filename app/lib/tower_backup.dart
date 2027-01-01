// A copy of all settings of a tower, for its owner. The tower gives it to nobody else: "backup" is an order
// like any other from an owner, signed and sealed (core/src/box.cpp, and TowerPanel::backup in handset.cpp).
//
// The tower answers with the commands that make its settings: "relay 1 name Gate", "low 30". Putting a backup
// back sends those that are different from what the tower has now. So it can be stopped half way and done again.
//
// For whoever changes this:
// - A new setting needs a line in the tower's answer, and its form in [_allowed]. Never allow a line that
//   gives a tower away ("own give", "own backup") or that switches a relay: a file must not be able to do that.
// - The tower's keys, its owners and its recovery code are not in it. A new tower is claimed over USB first.
import 'recovery.dart';

class TowerBackup {
  final String key, name; // of the tower it was made of
  final DateTime made;
  final List<String> lines;
  const TowerBackup(this.key, this.name, this.made, this.lines);

  static const file = LockedFile('HopCell tower backup', 40000);
  static const firmware = 8; // the first one that knows "backup"

  static final _allowed = [
    for (final s in [
      r'own name( .{1,24})?',
      r'relay [1-3] (use (off|relay|sensor)|name( .{1,24})?|mode (switch|(pulse|timed) \d{1,5})|level (high|low)|(closed|opened) .{1,60}|gap \d{1,4}|tell (on|off)|allow [0-9a-f]{64}( .{1,24})?)',
      r'device [a-z0-9-]{1,20}( \d{1,7}){1,12}',
      r'pin \d{6}', r'low (off|\d\d)', r'lora( \d{1,7}){5}', r'channel \d\d', r'uplink (off|[0-9a-f]{12})',
      r'place (off|-?\d{1,2}\.\d{6} -?\d{1,3}\.\d{6})', r'(map|updates|follow|alone|neighbours) (on|off)',
    ])
      RegExp('^$s\$'),
  ];
  static bool allowed(String line) => _allowed.any((r) => r.hasMatch(line));

  /// What the tower says to "backup". Null: it isn't all there.
  static List<String>? read(List<String> said) {
    final all = [for (final l in said.expand((x) => x.split('\n'))) if (l.startsWith('keep|')) l.substring(5).trimRight()];
    return all.length > 1 && all.last == 'end' ? all.sublist(0, all.length - 1).where(allowed).toList() : null;
  }

  Future<String> lock(String password) => file.lock({'key': key, 'name': name, 'made': made.millisecondsSinceEpoch, 'lines': lines}, password);

  /// Null: another password, or the file was changed.
  static Future<TowerBackup?> open(String text, String password) async => switch (await file.open(text, password)) {
    {'key': final String key, 'name': final String name, 'made': final int made, 'lines': final List<dynamic> lines} =>
      TowerBackup(key, name, DateTime.fromMillisecondsSinceEpoch(made), [for (final l in lines) if (l is String && allowed(l)) l]),
    _ => null,
  };

  /// What a line sets. Two lines with the same one can't both be true.
  static String sets(String line) {
    final w = line.split(' ');
    return switch (w[0]) {
      'relay' when w[2] == 'allow' => w.take(4).join(' '),
      'relay' => w.take(3).join(' '),
      'device' || 'own' => w.take(2).join(' '),
      _ => w[0],
    };
  }

  /// The orders that turn [now] into this, in the order to send them.
  List<String> changes(List<String> now) {
    final had = {for (final l in now) sets(l): l}, want = {for (final l in lines) sets(l): l};
    bool other(String l) => had[sets(l)] != l;
    final gone = [for (final k in had.keys) if (!want.containsKey(k)) k];
    return [
      // First whoever may not use a relay any more, so that this is done even if the rest fails.
      for (final k in gone) if (k.contains(' allow ')) k.replaceFirst(' allow ', ' remove '),
      // Two parts can have changed places, so their pins are made free first.
      for (final k in had.keys) if (k.startsWith('device ') && had[k] != want[k]) '$k off',
      for (final l in lines) if (l.startsWith('device ') && other(l)) l,
      for (final l in lines) if (!l.startsWith('device ') && !_last.contains(sets(l)) && other(l)) l,
      // These can end the connection that the orders come through.
      for (final k in _last) if (want[k] case final l? when other(l)) l,
    ];
  }

  static const _last = ['channel', 'follow', 'uplink', 'lora', 'alone'];

  /// Whether the tower only uses it after a restart.
  static bool needsRestart(String line) => const ['device', 'pin', 'channel', 'uplink'].contains(line.split(' ').first);

  /// Who is let in or taken off by these orders, for the owner to read first.
  static List<String> people(List<String> orders, List<String> now) {
    final names = {for (final l in now) if (l.contains(' allow ')) l.split(' ')[3]: l.split(' ').skip(4).join(' ')};
    return [
      for (final o in orders)
        if (o.split(' ') case ['relay', final n, final what && ('allow' || 'remove'), final key, ...final name])
          what == 'allow' ? '${name.isEmpty ? 'No name' : name.join(' ')} may use relay $n' : '${names[key] ?? 'Someone'} may no longer use relay $n',
    ];
  }
}
