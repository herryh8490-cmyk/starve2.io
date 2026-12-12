function fun18_token (f18p0,f18p1,f18p2,f18p3) {
	const v0fun18_token = (~(0163573 & f18p0) & f18p0) | (~(f18p0 & 0163573) & 0163573);
	const v1fun18_token = (~(f18p1 & 0155441) & f18p1) | (~(f18p1 & 0155441) & 0155441);
	const v2fun18_token = (0x19660d * (0124463 + f18p2) + 1013904223) % 0x100000000;
	const v3fun18_token = (8 << ((f18p3 >> 030) & 255)) + (040 << ((f18p3 >> 32) & 255)) + (030 << ((f18p3 >> 010) & 0377)) + (0x10 << ((f18p3 >> 020) & 0377));
	const v4fun18_token = fun19_token (v0fun18_token,v1fun18_token,v2fun18_token,v3fun18_token,v0fun18_token,v1fun18_token);
	const v5fun18_token = fun22_token (v2fun18_token,v3fun18_token,v0fun18_token,v1fun18_token,v2fun18_token);
	const v6fun18_token = fun20_token (v3fun18_token,v0fun18_token,v1fun18_token,v2fun18_token,v3fun18_token,v0fun18_token);
	const v7fun18_token = (07433571537 + 06263015 * ((v4fun18_token ^ v5fun18_token) + 0x664f)) % 4294967296;
	const v8fun18_token = (v7fun18_token | 0x96e6) & ~(0x96e6 & v7fun18_token);
	return v8fun18_token;
}

function fun13_token (f13p0,f13p1,f13p2,f13p3,f13p4,f13p5) {
	const v0fun13_token = (214013 * (0115100 + f13p0) + 011517303) % 040000000000;
	const v1fun13_token = (~(0xc338 & f13p1) & f13p1) | (~(f13p1 & 0xc338) & 0xc338);
	const v2fun13_token = (~(f13p2 & 0x8c10) & f13p2) | (~(f13p2 & 0x8c10) & 0x8c10);
	const v3fun13_token = 0145773 ^ f13p3;
	const v4fun13_token = (f13p4 + 3575) % 0xffdf;
	const v5fun13_token = (~(015424 & f13p5) & f13p5) | (~(f13p5 & 015424) & 015424);
	const v6fun13_token = fun15_token (v0fun13_token,v1fun13_token,v2fun13_token,v3fun13_token,v4fun13_token);
	const v7fun13_token = fun14_token (v5fun13_token,v0fun13_token,v1fun13_token,v2fun13_token,v3fun13_token,v4fun13_token);
	const v8fun13_token = fun35_token (v5fun13_token,v0fun13_token,v1fun13_token,v2fun13_token,v3fun13_token,v4fun13_token);
	const v9fun13_token = (0x3c6ef35f + 06263015 * ((v6fun13_token ^ v7fun13_token) + 0xed25)) % 4294967296;
	const v10fun13_token = (~(v9fun13_token & 0122232) & v9fun13_token) | (~(v9fun13_token & 0122232) & 0122232);
	return v10fun13_token;
}

function fun16_token (f16p0,f16p1,f16p2,f16p3,f16p4) {
	const v0fun16_token = ((f16p0 + 0x39b4) * 0x7fffffed + 0x7fffffc3) % 0x7fffffff;
	const v1fun16_token = 0173150 ^ f16p1;
	const v2fun16_token = (0x15a4e35 * (f16p2 + 0165620) + 01) % 4294967296;
	const v3fun16_token = (~(5467 & f16p3) & 5467) | (~(5467 & f16p3) & f16p3);
	const v4fun16_token = (f16p4 | 0x9ce5) & ~(0x9ce5 & f16p4);
	const v5fun16_token = fun17_token (v0fun16_token,v1fun16_token,v2fun16_token,v3fun16_token);
	const v6fun16_token = fun22_token (v4fun16_token,v0fun16_token,v1fun16_token,v2fun16_token,v3fun16_token);
	const v7fun16_token = fun33_token (v4fun16_token,v0fun16_token,v1fun16_token,v2fun16_token,v3fun16_token,v4fun16_token);
	const v8fun16_token = (0x10 << (((v5fun16_token ^ v6fun16_token) >> 030) & 255)) + (0x8 << (((v5fun16_token ^ v6fun16_token) >> 020) & 0377)) + (030 << (((v5fun16_token ^ v6fun16_token) >> 040) & 0xff)) + (040 << (((v5fun16_token ^ v6fun16_token) >> 010) & 0377));
	const v9fun16_token = (1664525 * (070135 + (v8fun16_token ^ v7fun16_token)) + 1013904223) % 4294967296;
	return v9fun16_token;
}

function fun11_token (f11p0,f11p1) {
	const v0fun11_token = (~(0120676 & f11p0) & f11p0) | (~(f11p0 & 0120676) & 0120676);
	const v1fun11_token = ((f11p1 + 0x4602) * 010161447155 + 0x3039) % 2147483648;
	const v2fun11_token = fun25_token (v0fun11_token,v1fun11_token,v0fun11_token);
	const v3fun11_token = fun12_token (v1fun11_token,v0fun11_token,v1fun11_token,v0fun11_token);
	const v4fun11_token = fun31_token (v1fun11_token,v0fun11_token,v1fun11_token,v0fun11_token,v1fun11_token);
	const v5fun11_token = v2fun11_token ^ 044215;
	const v6fun11_token = (0x7fffffed * (0122552 + (v5fun11_token ^ v4fun11_token)) + 0x7fffffc3) % 2147483647;
	return v6fun11_token;
}

function fun9_token (f9p0,f9p1,f9p2,f9p3,f9p4) {
	const v0fun9_token = (12345 + (23101 + f9p0) * 010161447155) % 0x80000000;
	const v1fun9_token = 58614 ^ f9p1;
	const v2fun9_token = ((f9p2 + 0xb0d3) * 214013 + 0x269ec3) % 0x100000000;
	const v3fun9_token = f9p3 ^ 40810;
	const v4fun9_token = (24 << ((f9p4 >> 24) & 255)) + (010 << ((f9p4 >> 0x20) & 0xff)) + (32 << ((f9p4 >> 010) & 255)) + (0x10 << ((f9p4 >> 0x10) & 0377));
	const v5fun9_token = fun23_token (v0fun9_token,v1fun9_token);
	const v6fun9_token = fun18_token (v2fun9_token,v3fun9_token,v4fun9_token,v0fun9_token);
	const v7fun9_token = fun10_token (v1fun9_token,v2fun9_token,v3fun9_token,v4fun9_token);
	const v8fun9_token = (24 << (((v5fun9_token ^ v6fun9_token) >> 030) & 0377)) + (040 << (((v5fun9_token ^ v6fun9_token) >> 16) & 0377)) + (010 << (((v5fun9_token ^ v6fun9_token) >> 040) & 0377)) + (020 << (((v5fun9_token ^ v6fun9_token) >> 8) & 0377));
	const v9fun9_token = (~(032514 & v8fun9_token) & v8fun9_token) | (~(v8fun9_token & 032514) & 032514);
	return v9fun9_token;
}

function fun36_token (f36p0,f36p1,f36p2,f36p3) {
	const v0fun36_token = 026762 ^ f36p0;
	const v1fun36_token = (~(f36p1 & 045741) & 045741) | (~(045741 & f36p1) & f36p1);
	const v2fun36_token = (040 << ((f36p2 >> 020) & 0377)) + (8 << ((f36p2 >> 32) & 255)) + (030 << ((f36p2 >> 030) & 255)) + (020 << ((f36p2 >> 8) & 255));
	const v3fun36_token = (~(0x103 & f36p3) & 0x103) | (~(0x103 & f36p3) & f36p3);
	const v4fun36_token = (040 << (((v0fun36_token ^ v1fun36_token) >> 040) & 0377)) + (0x8 << (((v0fun36_token ^ v1fun36_token) >> 8) & 0377)) + (0x18 << (((v0fun36_token ^ v1fun36_token) >> 030) & 255)) + (16 << (((v0fun36_token ^ v1fun36_token) >> 020) & 0377));
	const v5fun36_token = ((042535 + (v4fun36_token ^ v2fun36_token)) * 0x19660d + 1013904223) % 4294967296;
	const v6fun36_token = (06263015 * (0xd78e + (v5fun36_token ^ v3fun36_token)) + 1013904223) % 4294967296;
	return v6fun36_token;
}

function fun31_token (f31p0,f31p1,f31p2,f31p3,f31p4) {
	const v0fun31_token = (040 << ((f31p0 >> 0x18) & 0377)) + (16 << ((f31p0 >> 0x8) & 0xff)) + (0x18 << ((f31p0 >> 16) & 0377)) + (0x8 << ((f31p0 >> 32) & 0377));
	const v1fun31_token = (f31p1 + 39144) % 65406;
	const v2fun31_token = f31p2 ^ 0103417;
	const v3fun31_token = (~(0x93d1 & f31p3) & f31p3) | (~(f31p3 & 0x93d1) & 0x93d1);
	const v4fun31_token = (25975 | f31p4) & ~(25975 & f31p4);
	const v5fun31_token = fun36_token (v0fun31_token,v1fun31_token,v2fun31_token,v3fun31_token);
	const v6fun31_token = fun32_token (v4fun31_token,v0fun31_token,v1fun31_token,v2fun31_token,v3fun31_token);
	const v7fun31_token = fun35_token (v4fun31_token,v0fun31_token,v1fun31_token,v2fun31_token,v3fun31_token,v4fun31_token);
	const v8fun31_token = (045576 | v5fun31_token) & ~(045576 & v5fun31_token);
	const v9fun31_token = 0106711 ^ v8fun31_token;
	return v9fun31_token;
}

function fun26_token (f26p0,f26p1,f26p2,f26p3,f26p4) {
	const v0fun26_token = (24 << ((f26p0 >> 030) & 0377)) + (040 << ((f26p0 >> 16) & 0377)) + (020 << ((f26p0 >> 0x8) & 255)) + (0x8 << ((f26p0 >> 32) & 0xff));
	const v1fun26_token = (12345 + 1103515245 * (f26p1 + 05720)) % 2147483648;
	const v2fun26_token = (010 << ((f26p2 >> 0x8) & 0xff)) + (040 << ((f26p2 >> 040) & 255)) + (0x18 << ((f26p2 >> 020) & 0xff)) + (020 << ((f26p2 >> 24) & 255));
	const v3fun26_token = (0x1 + (f26p3 + 0xa16c) * 0126447065) % 040000000000;
	const v4fun26_token = (046227 | f26p4) & ~(f26p4 & 046227);
	const v5fun26_token = fun27_token (v0fun26_token,v1fun26_token);
	const v6fun26_token = fun32_token (v2fun26_token,v3fun26_token,v4fun26_token,v0fun26_token,v1fun26_token);
	const v7fun26_token = fun30_token (v2fun26_token,v3fun26_token,v4fun26_token,v0fun26_token,v1fun26_token,v2fun26_token);
	const v8fun26_token = (~(49323 & v5fun26_token) & 49323) | (~(49323 & v5fun26_token) & v5fun26_token);
	const v9fun26_token = ~(v8fun26_token & 46567) & (46567 | v8fun26_token);
	return v9fun26_token;
}

function fun17_token (f17p0,f17p1,f17p2,f17p3) {
	const v0fun17_token = (57611 | f17p0) & ~(f17p0 & 57611);
	const v1fun17_token = (06263015 * (f17p1 + 0157071) + 1013904223) % 4294967296;
	const v2fun17_token = f17p2 ^ 0xf57a;
	const v3fun17_token = (~(f17p3 & 1179) & f17p3) | (~(f17p3 & 1179) & 1179);
	const v4fun17_token = fun36_token (v0fun17_token,v1fun17_token,v2fun17_token,v3fun17_token);
	const v5fun17_token = fun21_token (v0fun17_token,v1fun17_token,v2fun17_token,v3fun17_token);
	const v6fun17_token = fun18_token (v0fun17_token,v1fun17_token,v2fun17_token,v3fun17_token);
	const v7fun17_token = (030 << (((v4fun17_token ^ v5fun17_token) >> 0x18) & 0377)) + (010 << (((v4fun17_token ^ v5fun17_token) >> 0x10) & 255)) + (16 << (((v4fun17_token ^ v5fun17_token) >> 040) & 255)) + (0x20 << (((v4fun17_token ^ v5fun17_token) >> 8) & 0377));
	const v8fun17_token = ~(0xf748 & v7fun17_token) & (v7fun17_token | 0xf748);
	return v8fun17_token;
}

function fun0_token (f0p0,f0p1,f0p2,f0p3,f0p4,f0p5) {
	const v0fun0_token = (0x3c6ef35f + (f0p0 + 070230) * 06263015) % 0x100000000;
	const v1fun0_token = (0x3c6ef35f + 06263015 * (13210 + f0p1)) % 0x100000000;
	const v2fun0_token = (~(076645 & f0p2) & 076645) | (~(076645 & f0p2) & f0p2);
	const v3fun0_token = (0x18 << ((f0p3 >> 24) & 255)) + (16 << ((f0p3 >> 8) & 0xff)) + (8 << ((f0p3 >> 16) & 255)) + (040 << ((f0p3 >> 040) & 0377));
	const v4fun0_token = (1 + (0x991f + f0p4) * 0126447065) % 0x100000000;
	const v5fun0_token = 0100415 ^ f0p5;
	const v6fun0_token = fun1_token (v0fun0_token,v1fun0_token,v2fun0_token);
	const v7fun0_token = fun21_token (v3fun0_token,v4fun0_token,v5fun0_token,v0fun0_token);
	const v8fun0_token = fun7_token (v1fun0_token,v2fun0_token,v3fun0_token,v4fun0_token);
	const v9fun0_token = v6fun0_token ^ 2959;
	const v10fun0_token = (010161447155 * (0x856f + (v9fun0_token ^ v8fun0_token)) + 030071) % 0x80000000;
	return v10fun0_token;
}

function fun19_token (f19p0,f19p1,f19p2,f19p3,f19p4,f19p5) {
	const v0fun19_token = 0x29db ^ f19p0;
	const v1fun19_token = (24 << ((f19p1 >> 020) & 0xff)) + (020 << ((f19p1 >> 040) & 0377)) + (040 << ((f19p1 >> 010) & 255)) + (010 << ((f19p1 >> 030) & 0xff));
	const v2fun19_token = (8 << ((f19p2 >> 16) & 255)) + (040 << ((f19p2 >> 030) & 0xff)) + (0x10 << ((f19p2 >> 8) & 0377)) + (030 << ((f19p2 >> 32) & 0377));
	const v3fun19_token = f19p3 ^ 0117516;
	const v4fun19_token = f19p4 ^ 0xa155;
	const v5fun19_token = ~(f19p5 & 027473) & (027473 | f19p5);
	const v6fun19_token = fun20_token (v0fun19_token,v1fun19_token,v2fun19_token,v3fun19_token,v4fun19_token,v5fun19_token);
	const v7fun19_token = fun20_token (v0fun19_token,v1fun19_token,v2fun19_token,v3fun19_token,v4fun19_token,v5fun19_token);
	const v8fun19_token = fun29_token (v0fun19_token,v1fun19_token,v2fun19_token,v3fun19_token,v4fun19_token);
	const v9fun19_token = (v6fun19_token | 3006) & ~(v6fun19_token & 3006);
	const v10fun19_token = ~(0x5f8c & v9fun19_token) & (v9fun19_token | 0x5f8c);
	return v10fun19_token;
}

function fun7_token (f7p0,f7p1,f7p2,f7p3) {
	const v0fun7_token = ~(0x8153 & f7p0) & (0x8153 | f7p0);
	const v1fun7_token = (24 << ((f7p1 >> 0x20) & 0377)) + (32 << ((f7p1 >> 010) & 255)) + (010 << ((f7p1 >> 020) & 0xff)) + (0x10 << ((f7p1 >> 0x18) & 255));
	const v2fun7_token = ~(f7p2 & 076465) & (076465 | f7p2);
	const v3fun7_token = 027720 ^ f7p3;
	const v4fun7_token = fun8_token (v0fun7_token,v1fun7_token,v2fun7_token,v3fun7_token);
	const v5fun7_token = fun21_token (v0fun7_token,v1fun7_token,v2fun7_token,v3fun7_token);
	const v6fun7_token = fun15_token (v0fun7_token,v1fun7_token,v2fun7_token,v3fun7_token,v0fun7_token);
	const v7fun7_token = (~(0175203 & v4fun7_token) & 0175203) | (~(0175203 & v4fun7_token) & v4fun7_token);
	const v8fun7_token = (0x269ec3 + 0x343fd * (44352 + (v7fun7_token ^ v6fun7_token))) % 0x100000000;
	return v8fun7_token;
}

function fun20_token (f20p0,f20p1,f20p2,f20p3,f20p4,f20p5) {
	const v0fun20_token = ~(f20p0 & 36133) & (f20p0 | 36133);
	const v1fun20_token = (0x3566 | f20p1) & ~(f20p1 & 0x3566);
	const v2fun20_token = (31390 | f20p2) & ~(f20p2 & 31390);
	const v3fun20_token = f20p3 ^ 0xfa51;
	const v4fun20_token = 016576 ^ f20p4;
	const v5fun20_token = (0x7fffffc3 + (f20p5 + 0xf9ce) * 017777777755) % 0x7fffffff;
	const v6fun20_token = fun28_token (v0fun20_token,v1fun20_token,v2fun20_token,v3fun20_token,v4fun20_token);
	const v7fun20_token = fun21_token (v5fun20_token,v0fun20_token,v1fun20_token,v2fun20_token);
	const v8fun20_token = fun29_token (v3fun20_token,v4fun20_token,v5fun20_token,v0fun20_token,v1fun20_token);
	const v9fun20_token = ((0172130 + (v6fun20_token ^ v7fun20_token)) * 017777777755 + 2147483587) % 2147483647;
	const v10fun20_token = (12345 + 0x41c64e6d * (0107630 + (v9fun20_token ^ v8fun20_token))) % 020000000000;
	return v10fun20_token;
}

function fun5_token (f5p0,f5p1,f5p2) {
	const v0fun5_token = (06263015 * (5294 + f5p0) + 07433571537) % 4294967296;
	const v1fun5_token = (f5p1 | 55665) & ~(55665 & f5p1);
	const v2fun5_token = (f5p2 + 54633) % 0xff7c;
	const v3fun5_token = fun16_token (v0fun5_token,v1fun5_token,v2fun5_token,v0fun5_token,v1fun5_token);
	const v4fun5_token = fun6_token (v2fun5_token,v0fun5_token,v1fun5_token,v2fun5_token,v0fun5_token,v1fun5_token);
	const v5fun5_token = fun21_token (v2fun5_token,v0fun5_token,v1fun5_token,v2fun5_token);
	const v6fun5_token = ~(43875 & v3fun5_token) & (43875 | v3fun5_token);
	const v7fun5_token = v6fun5_token ^ 15116;
	return v7fun5_token;
}

function fun12_token (f12p0,f12p1,f12p2,f12p3) {
	const v0fun12_token = (f12p0 | 0x3c48) & ~(f12p0 & 0x3c48);
	const v1fun12_token = 030033 ^ f12p1;
	const v2fun12_token = f12p2 ^ 0113472;
	const v3fun12_token = 0161344 ^ f12p3;
	const v4fun12_token = fun13_token (v0fun12_token,v1fun12_token,v2fun12_token,v3fun12_token,v0fun12_token,v1fun12_token);
	const v5fun12_token = fun21_token (v2fun12_token,v3fun12_token,v0fun12_token,v1fun12_token);
	const v6fun12_token = fun35_token (v2fun12_token,v3fun12_token,v0fun12_token,v1fun12_token,v2fun12_token,v3fun12_token);
	const v7fun12_token = (~(0xa0ae & v4fun12_token) & v4fun12_token) | (~(v4fun12_token & 0xa0ae) & 0xa0ae);
	const v8fun12_token = ((0103571 + (v7fun12_token ^ v6fun12_token)) * 0x343fd + 011517303) % 4294967296;
	return v8fun12_token;
}

function fun4_token (f4p0,f4p1) {
	const v0fun4_token = ((f4p0 + 0xc13c) * 010161447155 + 030071) % 0x80000000;
	const v1fun4_token = ((f4p1 + 0x7731) * 214013 + 2531011) % 0x100000000;
	const v2fun4_token = fun5_token (v0fun4_token,v1fun4_token,v0fun4_token);
	const v3fun4_token = fun29_token (v1fun4_token,v0fun4_token,v1fun4_token,v0fun4_token,v1fun4_token);
	const v4fun4_token = fun36_token (v0fun4_token,v1fun4_token,v0fun4_token,v1fun4_token);
	const v5fun4_token = (0x4617 | v2fun4_token) & ~(v2fun4_token & 0x4617);
	const v6fun4_token = 052437 ^ v5fun4_token;
	return v6fun4_token;
}

function fun10_token (f10p0,f10p1,f10p2,f10p3) {
	const v0fun10_token = (f10p0 + 0102752) % 65336;
	const v1fun10_token = (~(f10p1 & 0xb07d) & 0xb07d) | (~(0xb07d & f10p1) & f10p1);
	const v2fun10_token = (0x10 << ((f10p2 >> 010) & 255)) + (32 << ((f10p2 >> 0x18) & 0xff)) + (010 << ((f10p2 >> 040) & 0xff)) + (030 << ((f10p2 >> 020) & 0377));
	const v3fun10_token = (~(f10p3 & 25475) & 25475) | (~(25475 & f10p3) & f10p3);
	const v4fun10_token = fun11_token (v0fun10_token,v1fun10_token);
	const v5fun10_token = fun32_token (v2fun10_token,v3fun10_token,v0fun10_token,v1fun10_token,v2fun10_token);
	const v6fun10_token = fun23_token (v3fun10_token,v0fun10_token);
	const v7fun10_token = (0162202 + (v4fun10_token ^ v5fun10_token)) % 65531;
	const v8fun10_token = (~(v7fun10_token & 0110221) & 0110221) | (~(0110221 & v7fun10_token) & v7fun10_token);
	return v8fun10_token;
}

function fun35_token (f35p0,f35p1,f35p2,f35p3,f35p4,f35p5) {
	const v0fun35_token = f35p0 ^ 23409;
	const v1fun35_token = f35p1 ^ 26380;
	const v2fun35_token = f35p2 ^ 0150526;
	const v3fun35_token = 0107431 ^ f35p3;
	const v4fun35_token = (0x41c64e6d * (f35p4 + 0x80f9) + 12345) % 2147483648;
	const v5fun35_token = 0xa5fa ^ f35p5;
	const v6fun35_token = fun36_token (v0fun35_token,v1fun35_token,v2fun35_token,v3fun35_token);
	const v7fun35_token = fun36_token (v4fun35_token,v5fun35_token,v0fun35_token,v1fun35_token);
	const v8fun35_token = (0x15a4e35 * (19056 + (v6fun35_token ^ v7fun35_token)) + 01) % 0x100000000;
	return v8fun35_token;
}

function fun24_token (f24p0,f24p1,f24p2,f24p3,f24p4) {
	const v0fun24_token = ((0x25f4 + f24p0) * 1664525 + 0x3c6ef35f) % 4294967296;
	const v1fun24_token = (~(f24p1 & 7703) & f24p1) | (~(f24p1 & 7703) & 7703);
	const v2fun24_token = (f24p2 | 075053) & ~(075053 & f24p2);
	const v3fun24_token = (~(062135 & f24p3) & 062135) | (~(062135 & f24p3) & f24p3);
	const v4fun24_token = (010 << ((f24p4 >> 8) & 0377)) + (32 << ((f24p4 >> 0x18) & 0377)) + (0x18 << ((f24p4 >> 16) & 0377)) + (020 << ((f24p4 >> 0x20) & 255));
	const v5fun24_token = fun35_token (v0fun24_token,v1fun24_token,v2fun24_token,v3fun24_token,v4fun24_token,v0fun24_token);
	const v6fun24_token = fun36_token (v1fun24_token,v2fun24_token,v3fun24_token,v4fun24_token);
	const v7fun24_token = fun25_token (v0fun24_token,v1fun24_token,v2fun24_token);
	const v8fun24_token = (0x18 << (((v5fun24_token ^ v6fun24_token) >> 0x10) & 0xff)) + (010 << (((v5fun24_token ^ v6fun24_token) >> 010) & 0377)) + (0x20 << (((v5fun24_token ^ v6fun24_token) >> 0x18) & 0xff)) + (020 << (((v5fun24_token ^ v6fun24_token) >> 0x20) & 255));
	const v9fun24_token = v8fun24_token ^ 31710;
	return v9fun24_token;
}

function fun34_token (f34p0,f34p1) {
	const v0fun34_token = (011517303 + (f34p0 + 0xf59a) * 0641775) % 4294967296;
	const v1fun34_token = (030 << ((f34p1 >> 24) & 0xff)) + (020 << ((f34p1 >> 040) & 0xff)) + (010 << ((f34p1 >> 010) & 0377)) + (040 << ((f34p1 >> 16) & 0377));
	const v2fun34_token = fun35_token (v0fun34_token,v1fun34_token,v0fun34_token,v1fun34_token,v0fun34_token,v1fun34_token);
	const v3fun34_token = fun35_token (v0fun34_token,v1fun34_token,v0fun34_token,v1fun34_token,v0fun34_token,v1fun34_token);
	const v4fun34_token = fun36_token (v0fun34_token,v1fun34_token,v0fun34_token,v1fun34_token);
	const v5fun34_token = (0x10 << (((v2fun34_token ^ v3fun34_token) >> 0x20) & 255)) + (0x8 << (((v2fun34_token ^ v3fun34_token) >> 030) & 255)) + (24 << (((v2fun34_token ^ v3fun34_token) >> 020) & 0377)) + (0x20 << (((v2fun34_token ^ v3fun34_token) >> 0x8) & 255));
	const v6fun34_token = (~(v5fun34_token & 0155215) & 0155215) | (~(0155215 & v5fun34_token) & v5fun34_token);
	return v6fun34_token;
}

function fun30_token (f30p0,f30p1,f30p2,f30p3,f30p4,f30p5) {
	const v0fun30_token = (24 << ((f30p0 >> 030) & 0377)) + (040 << ((f30p0 >> 0x10) & 0377)) + (020 << ((f30p0 >> 010) & 0xff)) + (8 << ((f30p0 >> 040) & 0xff));
	const v1fun30_token = (0121117 | f30p1) & ~(f30p1 & 0121117);
	const v2fun30_token = (24 << ((f30p2 >> 24) & 255)) + (0x10 << ((f30p2 >> 0x20) & 255)) + (8 << ((f30p2 >> 16) & 255)) + (0x20 << ((f30p2 >> 010) & 255));
	const v3fun30_token = ~(32641 & f30p3) & (32641 | f30p3);
	const v4fun30_token = ((f30p4 + 35582) * 214013 + 2531011) % 4294967296;
	const v5fun30_token = ~(0x442 & f30p5) & (f30p5 | 0x442);
	const v6fun30_token = fun33_token (v0fun30_token,v1fun30_token,v2fun30_token,v3fun30_token,v4fun30_token,v5fun30_token);
	const v7fun30_token = fun31_token (v0fun30_token,v1fun30_token,v2fun30_token,v3fun30_token,v4fun30_token);
	const v8fun30_token = fun36_token (v5fun30_token,v0fun30_token,v1fun30_token,v2fun30_token);
	const v9fun30_token = (~(v6fun30_token & 0x1f8d) & 0x1f8d) | (~(0x1f8d & v6fun30_token) & v6fun30_token);
	const v10fun30_token = ~(3708 & v9fun30_token) & (v9fun30_token | 3708);
	return v10fun30_token;
}

function fun14_token (f14p0,f14p1,f14p2,f14p3,f14p4,f14p5) {
	const v0fun14_token = 072676 ^ f14p0;
	const v1fun14_token = (f14p1 + 0173061) % 0xffd5;
	const v2fun14_token = f14p2 ^ 0x7839;
	const v3fun14_token = ((0xb373 + f14p3) * 0126447065 + 0x1) % 4294967296;
	const v4fun14_token = (010 << ((f14p4 >> 0x10) & 255)) + (040 << ((f14p4 >> 030) & 0377)) + (0x18 << ((f14p4 >> 32) & 255)) + (020 << ((f14p4 >> 8) & 255));
	const v5fun14_token = (f14p5 | 45652) & ~(f14p5 & 45652);
	const v6fun14_token = fun15_token (v0fun14_token,v1fun14_token,v2fun14_token,v3fun14_token,v4fun14_token);
	const v7fun14_token = fun16_token (v5fun14_token,v0fun14_token,v1fun14_token,v2fun14_token,v3fun14_token);
	const v8fun14_token = fun30_token (v4fun14_token,v5fun14_token,v0fun14_token,v1fun14_token,v2fun14_token,v3fun14_token);
	const v9fun14_token = 46918 ^ v6fun14_token;
	const v10fun14_token = v9fun14_token ^ 056726;
	return v10fun14_token;
}
function entrypoint (token) {
	return fun0_token (token, 8260,46947,8004,37330,5330);
}

function fun6_token (f6p0,f6p1,f6p2,f6p3,f6p4,f6p5) {
	const v0fun6_token = (0x269ec3 + (f6p0 + 041073) * 0641775) % 0x100000000;
	const v1fun6_token = (0x41c64e6d * (022334 + f6p1) + 0x3039) % 0x80000000;
	const v2fun6_token = (14774 | f6p2) & ~(14774 & f6p2);
	const v3fun6_token = (48802 | f6p3) & ~(f6p3 & 48802);
	const v4fun6_token = ~(f6p4 & 24998) & (f6p4 | 24998);
	const v5fun6_token = (8 << ((f6p5 >> 010) & 0377)) + (0x10 << ((f6p5 >> 0x10) & 0377)) + (0x20 << ((f6p5 >> 32) & 0377)) + (0x18 << ((f6p5 >> 0x18) & 0xff));
	const v6fun6_token = fun7_token (v0fun6_token,v1fun6_token,v2fun6_token,v3fun6_token);
	const v7fun6_token = fun32_token (v4fun6_token,v5fun6_token,v0fun6_token,v1fun6_token,v2fun6_token);
	const v8fun6_token = fun7_token (v3fun6_token,v4fun6_token,v5fun6_token,v0fun6_token);
	const v9fun6_token = (0x18 << (((v6fun6_token ^ v7fun6_token) >> 0x18) & 0377)) + (0x8 << (((v6fun6_token ^ v7fun6_token) >> 0x20) & 0xff)) + (020 << (((v6fun6_token ^ v7fun6_token) >> 8) & 0377)) + (32 << (((v6fun6_token ^ v7fun6_token) >> 020) & 0xff));
	const v10fun6_token = (((v9fun6_token ^ v8fun6_token) + 35404) * 0641775 + 011517303) % 0x100000000;
	return v10fun6_token;
}

function fun3_token (f3p0,f3p1,f3p2,f3p3,f3p4) {
	const v0fun3_token = 0xfc3a ^ f3p0;
	const v1fun3_token = (2531011 + 0x343fd * (f3p1 + 0xa328)) % 040000000000;
	const v2fun3_token = (0x3c6ef35f + (f3p2 + 0125623) * 0x19660d) % 0x100000000;
	const v3fun3_token = (0x10 << ((f3p3 >> 040) & 0xff)) + (8 << ((f3p3 >> 030) & 0377)) + (0x20 << ((f3p3 >> 16) & 0377)) + (0x18 << ((f3p3 >> 0x8) & 0xff));
	const v4fun3_token = (f3p4 | 0x5588) & ~(f3p4 & 0x5588);
	const v5fun3_token = fun4_token (v0fun3_token,v1fun3_token);
	const v6fun3_token = fun12_token (v2fun3_token,v3fun3_token,v4fun3_token,v0fun3_token);
	const v7fun3_token = fun26_token (v1fun3_token,v2fun3_token,v3fun3_token,v4fun3_token,v0fun3_token);
	const v8fun3_token = ~(0145756 & v5fun3_token) & (v5fun3_token | 0145756);
	const v9fun3_token = (030071 + (0x1d43 + (v8fun3_token ^ v7fun3_token)) * 1103515245) % 2147483648;
	return v9fun3_token;
}

function fun29_token (f29p0,f29p1,f29p2,f29p3,f29p4) {
	const v0fun29_token = (017777777703 + 0x7fffffed * (f29p0 + 0176372)) % 0x7fffffff;
	const v1fun29_token = ((043425 + f29p1) * 214013 + 011517303) % 4294967296;
	const v2fun29_token = (0x269ec3 + (22845 + f29p2) * 0641775) % 4294967296;
	const v3fun29_token = (32 << ((f29p3 >> 020) & 255)) + (16 << ((f29p3 >> 010) & 0377)) + (010 << ((f29p3 >> 0x20) & 255)) + (24 << ((f29p3 >> 030) & 255));
	const v4fun29_token = (~(f29p4 & 027337) & f29p4) | (~(f29p4 & 027337) & 027337);
	const v5fun29_token = fun35_token (v0fun29_token,v1fun29_token,v2fun29_token,v3fun29_token,v4fun29_token,v0fun29_token);
	const v6fun29_token = fun30_token (v1fun29_token,v2fun29_token,v3fun29_token,v4fun29_token,v0fun29_token,v1fun29_token);
	const v7fun29_token = fun36_token (v2fun29_token,v3fun29_token,v4fun29_token,v0fun29_token);
	const v8fun29_token = (8 << (((v5fun29_token ^ v6fun29_token) >> 030) & 0xff)) + (0x10 << (((v5fun29_token ^ v6fun29_token) >> 16) & 255)) + (030 << (((v5fun29_token ^ v6fun29_token) >> 8) & 0377)) + (0x20 << (((v5fun29_token ^ v6fun29_token) >> 040) & 0xff));
	const v9fun29_token = v8fun29_token ^ 0105164;
	return v9fun29_token;
}

function fun21_token (f21p0,f21p1,f21p2,f21p3) {
	const v0fun21_token = (2147483587 + 017777777755 * (0111052 + f21p0)) % 2147483647;
	const v1fun21_token = f21p1 ^ 57623;
	const v2fun21_token = (~(f21p2 & 40280) & f21p2) | (~(f21p2 & 40280) & 40280);
	const v3fun21_token = (~(f21p3 & 060031) & f21p3) | (~(f21p3 & 060031) & 060031);
	const v4fun21_token = fun27_token (v0fun21_token,v1fun21_token);
	const v5fun21_token = fun27_token (v2fun21_token,v3fun21_token);
	const v6fun21_token = fun22_token (v0fun21_token,v1fun21_token,v2fun21_token,v3fun21_token,v0fun21_token);
	const v7fun21_token = (~(43902 & v4fun21_token) & 43902) | (~(43902 & v4fun21_token) & v4fun21_token);
	const v8fun21_token = (021236 | v7fun21_token) & ~(021236 & v7fun21_token);
	return v8fun21_token;
}

function fun8_token (f8p0,f8p1,f8p2,f8p3) {
	const v0fun8_token = (32 << ((f8p0 >> 0x20) & 0xff)) + (020 << ((f8p0 >> 16) & 0xff)) + (0x18 << ((f8p0 >> 0x18) & 0377)) + (8 << ((f8p0 >> 010) & 0377));
	const v1fun8_token = (1 + (0xc5a3 + f8p1) * 0126447065) % 0x100000000;
	const v2fun8_token = (~(0116202 & f8p2) & f8p2) | (~(f8p2 & 0116202) & 0116202);
	const v3fun8_token = 18768 ^ f8p3;
	const v4fun8_token = fun15_token (v0fun8_token,v1fun8_token,v2fun8_token,v3fun8_token,v0fun8_token);
	const v5fun8_token = fun9_token (v1fun8_token,v2fun8_token,v3fun8_token,v0fun8_token,v1fun8_token);
	const v6fun8_token = fun34_token (v2fun8_token,v3fun8_token);
	const v7fun8_token = (2531011 + ((v4fun8_token ^ v5fun8_token) + 0x89d7) * 0x343fd) % 040000000000;
	const v8fun8_token = (((v7fun8_token ^ v6fun8_token) + 040577) * 06263015 + 1013904223) % 4294967296;
	return v8fun8_token;
}

function fun1_token (f1p0,f1p1,f1p2) {
	const v0fun1_token = (0x3039 + (0114213 + f1p0) * 010161447155) % 2147483648;
	const v1fun1_token = (0xac55 | f1p1) & ~(f1p1 & 0xac55);
	const v2fun1_token = (030 << ((f1p2 >> 0x18) & 0377)) + (0x8 << ((f1p2 >> 020) & 255)) + (0x10 << ((f1p2 >> 040) & 255)) + (32 << ((f1p2 >> 0x8) & 255));
	const v3fun1_token = fun24_token (v0fun1_token,v1fun1_token,v2fun1_token,v0fun1_token,v1fun1_token);
	const v4fun1_token = fun33_token (v2fun1_token,v0fun1_token,v1fun1_token,v2fun1_token,v0fun1_token,v1fun1_token);
	const v5fun1_token = fun2_token (v2fun1_token,v0fun1_token);
	const v6fun1_token = (0x10 << (((v3fun1_token ^ v4fun1_token) >> 040) & 255)) + (030 << (((v3fun1_token ^ v4fun1_token) >> 24) & 255)) + (0x20 << (((v3fun1_token ^ v4fun1_token) >> 8) & 0377)) + (8 << (((v3fun1_token ^ v4fun1_token) >> 020) & 255));
	const v7fun1_token = (8 << (((v6fun1_token ^ v5fun1_token) >> 040) & 255)) + (16 << (((v6fun1_token ^ v5fun1_token) >> 010) & 0xff)) + (32 << (((v6fun1_token ^ v5fun1_token) >> 020) & 0377)) + (24 << (((v6fun1_token ^ v5fun1_token) >> 24) & 0xff));
	return v7fun1_token;
}

function fun15_token (f15p0,f15p1,f15p2,f15p3,f15p4) {
	const v0fun15_token = f15p0 ^ 0xf238;
	const v1fun15_token = (030 << ((f15p1 >> 0x20) & 0xff)) + (8 << ((f15p1 >> 0x10) & 0377)) + (040 << ((f15p1 >> 8) & 255)) + (0x10 << ((f15p1 >> 030) & 0xff));
	const v2fun15_token = (0126447065 * (f15p2 + 0xb5c3) + 1) % 4294967296;
	const v3fun15_token = (~(f15p3 & 0x75c) & 0x75c) | (~(0x75c & f15p3) & f15p3);
	const v4fun15_token = (~(f15p4 & 0154444) & 0154444) | (~(0154444 & f15p4) & f15p4);
	const v5fun15_token = fun16_token (v0fun15_token,v1fun15_token,v2fun15_token,v3fun15_token,v4fun15_token);
	const v6fun15_token = fun33_token (v0fun15_token,v1fun15_token,v2fun15_token,v3fun15_token,v4fun15_token,v0fun15_token);
	const v7fun15_token = fun22_token (v1fun15_token,v2fun15_token,v3fun15_token,v4fun15_token,v0fun15_token);
	const v8fun15_token = v5fun15_token ^ 0160173;
	const v9fun15_token = (06263015 * ((v8fun15_token ^ v7fun15_token) + 05735) + 07433571537) % 4294967296;
	return v9fun15_token;
}

function fun27_token (f27p0,f27p1) {
	const v0fun27_token = (0x19660d * (f27p0 + 0xae78) + 07433571537) % 0x100000000;
	const v1fun27_token = f27p1 ^ 0xcf58;
	const v2fun27_token = fun28_token (v0fun27_token,v1fun27_token,v0fun27_token,v1fun27_token,v0fun27_token);
	const v3fun27_token = fun32_token (v1fun27_token,v0fun27_token,v1fun27_token,v0fun27_token,v1fun27_token);
	const v4fun27_token = fun36_token (v0fun27_token,v1fun27_token,v0fun27_token,v1fun27_token);
	const v5fun27_token = ((v2fun27_token ^ v3fun27_token) + 042551) % 0177515;
	const v6fun27_token = (0x1 + 22695477 * ((v5fun27_token ^ v4fun27_token) + 0160265)) % 4294967296;
	return v6fun27_token;
}

function fun32_token (f32p0,f32p1,f32p2,f32p3,f32p4) {
	const v0fun32_token = (~(0122333 & f32p0) & f32p0) | (~(f32p0 & 0122333) & 0122333);
	const v1fun32_token = 0141706 ^ f32p1;
	const v2fun32_token = f32p2 ^ 0121224;
	const v3fun32_token = ((f32p3 + 0102700) * 2147483629 + 0x7fffffc3) % 0x7fffffff;
	const v4fun32_token = (0x20 << ((f32p4 >> 020) & 0377)) + (16 << ((f32p4 >> 010) & 0xff)) + (010 << ((f32p4 >> 0x20) & 0xff)) + (0x18 << ((f32p4 >> 24) & 0377));
	const v5fun32_token = fun33_token (v0fun32_token,v1fun32_token,v2fun32_token,v3fun32_token,v4fun32_token,v0fun32_token);
	const v6fun32_token = fun33_token (v1fun32_token,v2fun32_token,v3fun32_token,v4fun32_token,v0fun32_token,v1fun32_token);
	const v7fun32_token = fun36_token (v2fun32_token,v3fun32_token,v4fun32_token,v0fun32_token);
	const v8fun32_token = (0124725 | v5fun32_token) & ~(v5fun32_token & 0124725);
	const v9fun32_token = (011517303 + ((v8fun32_token ^ v7fun32_token) + 53616) * 0x343fd) % 040000000000;
	return v9fun32_token;
}

function fun28_token (f28p0,f28p1,f28p2,f28p3,f28p4) {
	const v0fun28_token = (16 << ((f28p0 >> 32) & 255)) + (24 << ((f28p0 >> 030) & 0377)) + (8 << ((f28p0 >> 010) & 0xff)) + (040 << ((f28p0 >> 020) & 0377));
	const v1fun28_token = f28p1 ^ 55978;
	const v2fun28_token = (0x19660d * (f28p2 + 0xb76) + 07433571537) % 0x100000000;
	const v3fun28_token = ~(f28p3 & 073662) & (f28p3 | 073662);
	const v4fun28_token = (0x8 << ((f28p4 >> 0x8) & 255)) + (24 << ((f28p4 >> 0x20) & 255)) + (0x10 << ((f28p4 >> 030) & 0377)) + (040 << ((f28p4 >> 020) & 0xff));
	const v5fun28_token = fun32_token (v0fun28_token,v1fun28_token,v2fun28_token,v3fun28_token,v4fun28_token);
	const v6fun28_token = fun29_token (v0fun28_token,v1fun28_token,v2fun28_token,v3fun28_token,v4fun28_token);
	const v7fun28_token = fun36_token (v0fun28_token,v1fun28_token,v2fun28_token,v3fun28_token);
	const v8fun28_token = (020 << (((v5fun28_token ^ v6fun28_token) >> 0x20) & 0377)) + (0x18 << (((v5fun28_token ^ v6fun28_token) >> 8) & 255)) + (010 << (((v5fun28_token ^ v6fun28_token) >> 030) & 0377)) + (040 << (((v5fun28_token ^ v6fun28_token) >> 0x10) & 255));
	const v9fun28_token = ~(23686 & v8fun28_token) & (23686 | v8fun28_token);
	return v9fun28_token;
}

function fun22_token (f22p0,f22p1,f22p2,f22p3,f22p4) {
	const v0fun22_token = ((f22p0 + 0xc015) * 1103515245 + 030071) % 020000000000;
	const v1fun22_token = (f22p1 + 0147272) % 0xff39;
	const v2fun22_token = f22p2 ^ 25250;
	const v3fun22_token = (~(f22p3 & 10903) & 10903) | (~(10903 & f22p3) & f22p3);
	const v4fun22_token = (~(f22p4 & 0x8416) & 0x8416) | (~(0x8416 & f22p4) & f22p4);
	const v5fun22_token = fun31_token (v0fun22_token,v1fun22_token,v2fun22_token,v3fun22_token,v4fun22_token);
	const v6fun22_token = fun23_token (v0fun22_token,v1fun22_token);
	const v7fun22_token = fun31_token (v2fun22_token,v3fun22_token,v4fun22_token,v0fun22_token,v1fun22_token);
	const v8fun22_token = (0x1 + 22695477 * ((v5fun22_token ^ v6fun22_token) + 046333)) % 040000000000;
	const v9fun22_token = (~(7922 & v8fun22_token) & v8fun22_token) | (~(v8fun22_token & 7922) & 7922);
	return v9fun22_token;
}

function fun23_token (f23p0,f23p1) {
	const v0fun23_token = 24508 ^ f23p0;
	const v1fun23_token = (020 << ((f23p1 >> 020) & 255)) + (030 << ((f23p1 >> 8) & 0377)) + (040 << ((f23p1 >> 040) & 0xff)) + (010 << ((f23p1 >> 24) & 0xff));
	const v2fun23_token = fun26_token (v0fun23_token,v1fun23_token,v0fun23_token,v1fun23_token,v0fun23_token);
	const v3fun23_token = fun28_token (v1fun23_token,v0fun23_token,v1fun23_token,v0fun23_token,v1fun23_token);
	const v4fun23_token = fun24_token (v0fun23_token,v1fun23_token,v0fun23_token,v1fun23_token,v0fun23_token);
	const v5fun23_token = (2147483629 * ((v2fun23_token ^ v3fun23_token) + 0x2c05) + 2147483587) % 0x7fffffff;
	const v6fun23_token = (~(v5fun23_token & 0117737) & 0117737) | (~(0117737 & v5fun23_token) & v5fun23_token);
	return v6fun23_token;
}

function fun25_token (f25p0,f25p1,f25p2) {
	const v0fun25_token = 23323 ^ f25p0;
	const v1fun25_token = (011517303 + (0170421 + f25p1) * 0641775) % 0x100000000;
	const v2fun25_token = (f25p2 | 24198) & ~(f25p2 & 24198);
	const v3fun25_token = fun26_token (v0fun25_token,v1fun25_token,v2fun25_token,v0fun25_token,v1fun25_token);
	const v4fun25_token = fun26_token (v2fun25_token,v0fun25_token,v1fun25_token,v2fun25_token,v0fun25_token);
	const v5fun25_token = fun26_token (v1fun25_token,v2fun25_token,v0fun25_token,v1fun25_token,v2fun25_token);
	const v6fun25_token = (0x10 << (((v3fun25_token ^ v4fun25_token) >> 040) & 0377)) + (010 << (((v3fun25_token ^ v4fun25_token) >> 0x8) & 0377)) + (030 << (((v3fun25_token ^ v4fun25_token) >> 030) & 0xff)) + (040 << (((v3fun25_token ^ v4fun25_token) >> 16) & 255));
	const v7fun25_token = v6fun25_token ^ 074715;
	return v7fun25_token;
}

function fun33_token (f33p0,f33p1,f33p2,f33p3,f33p4,f33p5) {
	const v0fun33_token = (f33p0 + 0xcd03) % 65496;
	const v1fun33_token = (16 << ((f33p1 >> 020) & 0xff)) + (24 << ((f33p1 >> 8) & 255)) + (040 << ((f33p1 >> 0x18) & 0xff)) + (010 << ((f33p1 >> 0x20) & 255));
	const v2fun33_token = f33p2 ^ 8102;
	const v3fun33_token = (0x18 << ((f33p3 >> 16) & 0xff)) + (040 << ((f33p3 >> 040) & 255)) + (010 << ((f33p3 >> 030) & 0xff)) + (020 << ((f33p3 >> 8) & 255));
	const v4fun33_token = (~(f33p4 & 071767) & 071767) | (~(071767 & f33p4) & f33p4);
	const v5fun33_token = (1 + (0171435 + f33p5) * 22695477) % 040000000000;
	const v6fun33_token = fun34_token (v0fun33_token,v1fun33_token);
	const v7fun33_token = fun34_token (v2fun33_token,v3fun33_token);
	const v8fun33_token = fun34_token (v4fun33_token,v5fun33_token);
	const v9fun33_token = (45290 + (v6fun33_token ^ v7fun33_token)) % 65334;
	const v10fun33_token = 0xd917 ^ v9fun33_token;
	return v10fun33_token;
}

function fun2_token (f2p0,f2p1) {
	const v0fun2_token = (020 << ((f2p0 >> 010) & 255)) + (040 << ((f2p0 >> 16) & 0xff)) + (010 << ((f2p0 >> 0x20) & 255)) + (24 << ((f2p0 >> 030) & 0xff));
	const v1fun2_token = (32 << ((f2p1 >> 040) & 255)) + (24 << ((f2p1 >> 0x18) & 0xff)) + (010 << ((f2p1 >> 010) & 0377)) + (0x10 << ((f2p1 >> 16) & 0377));
	const v2fun2_token = fun30_token (v0fun2_token,v1fun2_token,v0fun2_token,v1fun2_token,v0fun2_token,v1fun2_token);
	const v3fun2_token = fun3_token (v0fun2_token,v1fun2_token,v0fun2_token,v1fun2_token,v0fun2_token);
	const v4fun2_token = fun27_token (v1fun2_token,v0fun2_token);
	const v5fun2_token = (v2fun2_token | 0161653) & ~(0161653 & v2fun2_token);
	const v6fun2_token = 020221 ^ v5fun2_token;
	return v6fun2_token;
}