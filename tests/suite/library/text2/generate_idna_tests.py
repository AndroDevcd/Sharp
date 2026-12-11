import sys
sys.stdout.reconfigure(encoding="utf-8", newline="\n")

samples = [
    "ليهمابتكلموشعربي؟", "他们为什么不说中文", "他們爲什麽不說中文", "Pročprostěnemluvíčesky", "למההםפשוטלאמדבריםעברית",
    "यहलोगहिन्दीक्योंनहींबोलसकतेहैं", "なぜみんな日本語を話してくれないのか", "세계의모든사람들이한국어를이해한다면얼마나좋을까",
    "почемужеонинеговорятпорусски", "PorquénopuedensimplementehablarenEspañol", "TạisaohọkhôngthểchỉnóitiếngViệt",
    "3年B組金八先生", "安室奈美恵-with-SUPER-MONKEYS", "Hello-Another-Way-それぞれの場所", "ひとつ屋根の下2", "MajiでKoiする5秒前",
    "パフィーdeルンバ", "そのスピードで", "-> $1.00 <-", "bücher", "münchen", "abc", "é", "日本語", "a", "ü", "-é", "é-", "ab--cé",
    "😀", "\U0010ffff", "ᄀ" , "Ωmega", "ÅÅÅÅÅÅÅÅÅÅ",
]
domains = ["münchen.de", "bücher.example", "日本語.jp", "ドメイン.テスト", "例え.テスト", "пример.рф", "مثال.إختبار", "ñandú.com", "a.b.c",
           "xn--mnchen-3ya.de", "www.çiçek.com.tr", "bücher.de"]


def pts(s):
    return "new _int64[] { " + ", ".join(str(ord(c)) for c in s) + " }"


print("    tests \"punycode_vectors\" {")
print("        test \"the sample strings of RFC 3492 section 7.1 and more, encoded and decoded (expected values from Python's punycode codec)\" {")
for s in samples:
    enc = s.encode("punycode").decode("ascii")
    print("            check_punycode(%s, \"%s\");" % (pts(s), enc))
print("        }")
print("    }")
print("")
print("    tests \"domain_vectors\" {")
print("        test \"names converted both ways (expected values from Python's idna codec, IDNA 2003, where it agrees with the non-transitional processing)\" {")
for d in domains:
    try:
        enc = d.encode("idna").decode("ascii")
    except Exception as e:
        continue
    print("            check_domain(%s, \"%s\");" % (pts(d), enc))
print("        }")
print("    }")
