// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The codeplug editor's NXDN ID list (DM32-nxdn-p25 docs/spec/dmr-networks.md 4, 4.1): radioid.net's nxdn.csv read as
// tools/net_write.py read_nxdn_ids reads it, and the directory file byte for byte what its encode_dirs writes. The
// digests below are net_write.py's; with NET_WRITE set to its path the test also runs it and compares the bytes.
import assert from "node:assert/strict";
import { test } from "node:test";
import { createHash } from "node:crypto";
import { execFileSync } from "node:child_process";
import { mkdtempSync, writeFileSync, existsSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { readNxdnIds, newReport, encodeDirs, decodeDirs, dirsFrom, dirsFile, withDirectory, findDir, dirBase, iddbRoomEnd, textOf,
	NXDN_ID_TAG, PAGE } from "../static/js/codeplug/netdir.js";
import { FakeCpsRadio } from "../static/js/codeplug/fakecps.js";
import { CpsSerial } from "../static/js/codeplug/transport.js";

const BUILT = 1700000000;
// Sample calls only (Q prefixes are never issued)
const CSV = [
	"\uFEFFRADIO_ID,CALLSIGN,FIRST_NAME,LAST_NAME,CITY,STATE,COUNTRY",
	"1001,QX1ABC,Ann,Sample,Town,State,Country",
	"1002,QX2DEF,\"José, Jr\",Sample,Town,State,Country",
	"65535,QY9ZZZ,Bob,,,,",
	"65536,QX1BIG,Too,Big,,,",
	"1001,QX1DUP,Second,,,,",
	"# a comment",
	",QX0NON,No id",
	"",
	"2001,QX3GHI,,,,,",
	"2002,,,,,,",
	"3001,QX4JKL,Ōta,,,,",
	"3002,QX5MNO,Bartholomew-Maximilian,,,,",
	" 4001 , QX6PQR ,  Eve  ,,,,",
	"12x,QX7STU,Bad,,,,",
	"0,QX8VWX,Zero,,,,",
].join("\r\n") + "\r\n";
// Enough IDs for many record pages and index entries
const BIG = "RADIO_ID,CALLSIGN,FIRST_NAME\n" + Array.from({ length: 6000 }, (_, i) => `${3 + i * 7},QX${i % 10}${String.fromCharCode(65 + (i % 26))}${i},Name${i}`).join("\n");
const bytes = (s) => Uint8Array.from(s, (c) => c.charCodeAt(0));
const TGIF = { tag: "TGIF", kind: 0, strings: 2, records: [[91, bytes("Worldwide"), bytes("All")], [3100, bytes("USA"), new Uint8Array(0)]] };
// sha256 of net_write.py encode_dirs for these lists at BUILT
const SHA = {
	small: "2b7b563eb4df6808a44ff4be0b820a872c2f4f769e41b93c398a46ba1b28f980",
	big: "dfd9483441a3665ea263e2a2e232b50fd8e67ea918419edf0fe579184a3e222e",
	both: "f50755014e69e2fc735f67ca2a64e83427551e04ec0f795cdf86f9066a0d1761",
};

const sha = (b) => createHash("sha256").update(b).digest("hex");
const nxdn = (records) => ({ tag: NXDN_ID_TAG, kind: 0, strings: 1, records });

test("nxdn.csv is read as net_write.py reads it", () => {
	const report = newReport();
	const recs = readNxdnIds(CSV, { report });
	assert.deepEqual(recs.map(([id, name]) => [id, textOf(name)]), [
		[1001, "QX1ABC Ann"], [1002, "QX2DEF José, Jr"], [2001, "QX3GHI"], [2002, "2002"], [3001, "QX4JKL Ota"],
		[3002, "QX5MNO Bartholomew-Maxim"], [4001, "QX6PQR Eve"], [65535, "QY9ZZZ Bob"]]);
	// 65536, 12x and 0 begin as an ID but are none; the header, the comment and the line without an ID are not counted
	assert.deepEqual(report, { replaced: 1, cut: 1, unread: 3 });
	assert.equal(readNxdnIds("RADIO_ID,CALLSIGN\nnothing here\n").length, 0);
});

test("the directory file is net_write.py's, byte for byte", () => {
	const small = encodeDirs([nxdn(readNxdnIds(CSV))], BUILT);
	const big = encodeDirs([nxdn(readNxdnIds(BIG))], BUILT);
	assert.equal(sha(small), SHA.small);
	assert.equal(sha(big), SHA.big);
	assert.ok(big.length > 20 * PAGE);
	// the list added to a file with a talkgroup directory keeps that one as it was
	const radio = dirsFrom(encodeDirs([TGIF], 1));
	const next = withDirectory(radio, NXDN_ID_TAG, nxdn(readNxdnIds(CSV)), BUILT);
	assert.equal(sha(dirsFile(next)), SHA.both);
	assert.deepEqual(decodeDirs(dirsFile(next)).list[0], TGIF);
	// read back, and taken out again
	assert.equal(findDir(dirsFrom(dirsFile(next)), NXDN_ID_TAG).records.length, 8);
	assert.deepEqual(withDirectory(next, NXDN_ID_TAG, null, 1).list, [TGIF]);
	assert.equal(dirsFile(withDirectory(dirsFrom(null), NXDN_ID_TAG, null)), null);
	// a file the editor can't read is unknown, never none
	assert.equal(dirsFrom(new Uint8Array(PAGE).fill(0x55)), null);
});

test("net_write.py itself gives the same bytes (NET_WRITE=path/to/net_write.py)", { skip: !process.env.NET_WRITE && "NET_WRITE not set" }, () => {
	assert.ok(existsSync(process.env.NET_WRITE));
	const dir = mkdtempSync(join(tmpdir(), "nxdn-ids-"));
	const py = `import sys, hashlib, os
sys.path.insert(0, os.path.dirname(sys.argv[1]))
import net_write as nw
r = {"replaced": 0, "cut": 0}
recs = nw.read_nxdn_ids(sys.argv[2], r)
print(hashlib.sha256(nw.encode_dirs([(nw.NXDN_ID_TAG, 0, 1, recs)], ${BUILT})).hexdigest(), r["replaced"], r["cut"], sum(n for _, n in r.get("unread", [])))
tg = [(91, b"Worldwide", b"All"), (3100, b"USA", b"")]
if sys.argv[3] == "both":
    print(hashlib.sha256(nw.encode_dirs([(b"TGIF    ", 0, 2, tg), (nw.NXDN_ID_TAG, 0, 1, recs)], ${BUILT})).hexdigest())
`;
	for (const [name, text, extra] of [["small", CSV, "both"], ["big", BIG, ""]]) {
		const csv = join(dir, `${name}.csv`);
		writeFileSync(csv, text);
		const out = execFileSync("python3", ["-B", "-c", py, process.env.NET_WRITE, csv, extra], { encoding: "utf8" }).trim().split("\n");
		const report = newReport();
		const file = encodeDirs([nxdn(readNxdnIds(text, { report }))], BUILT);
		assert.equal(out[0], `${sha(file)} ${report.replaced} ${report.cut} ${report.unread}`);
		assert.equal(out[0].split(" ")[0], SHA[name]);
		if (extra) assert.equal(out[1], SHA.both);
	}
});

test("the list goes to the radio's directory area and is read back", async () => {
	const codeplug = { names: ["DM-32UV"], base: 0x700000, end: 0xF00000 };
	const radio = new FakeCpsRadio({ ...codeplug, board: "DM-32UV", features: "FM,DMR,NXDN" });
	const c = new CpsSerial(radio.stream());
	await c.identify([{ codeplug }]);
	assert.equal(c.dirBase, dirBase(0x800000));
	assert.equal(iddbRoomEnd(0x800000), 0x800000 - 0x80000);
	assert.deepEqual(await c.readDirs(), { file: null });
	const file = dirsFile(withDirectory(dirsFrom(null), NXDN_ID_TAG, nxdn(readNxdnIds(BIG)), BUILT));
	const plan = await c.planDirs(file);
	assert.equal(plan.pages, file.length / PAGE);
	await c.writeDirs(plan);
	assert.deepEqual((await c.readDirs()).file, file);
	assert.equal(radio.spi.subarray(0x700000 + c.dirBase, 0x700000 + c.dirBase + file.length).every((x, i) => x === file[i]), true);
	assert.equal((await c.planDirs(file, file)).pages, 0);
	// removed: the header page erased, so the radio holds no file
	await c.writeDirs(await c.planDirs(null));
	assert.deepEqual(await c.readDirs(), { file: null });
});
