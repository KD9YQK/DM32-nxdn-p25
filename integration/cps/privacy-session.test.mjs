// SPDX-License-Identifier: MIT
// Copyright (c) 2026 lyra XE1POC
import { test } from "node:test";
import assert from "node:assert/strict";
import { empty, decode, encode, newChannel } from "../static/js/codeplug/model.js";
import { DMR_PRIV, channelAddr } from "../static/js/codeplug/records.js";
import { KV_ADDR, decodeArea, putArea } from "../static/js/codeplug/kv.js";
import { exportTable, exportDmrPrivacy } from "../static/js/codeplug/csv.js";
import { encryptBackup, decryptBackup } from "../static/js/codeplug/protected-backup.js";
import { checkCompanion, finishPrivacyWrite, missingReference, publicCodeplug } from "../static/js/editor/privacy-session.js";
import { fromBytes, saveBytes, secretFreeBytes, settingsForWrite, writeBaseline } from "../static/js/editor/files.js";

function sample() {
	const m = empty();
	m.channels = [1, 255, 9].map((n, i) => newChannel({ name: "Test " + i, mode: "dmr",
		rxHz: 438000000, txHz: 438000000, dmrPrivacy: i === 2 ? DMR_PRIV.enhanced : DMR_PRIV.basic, dmrPrivacyKey: n }));
	m.keyring = [{ alg: 0x21, id: 9, key: "DDBBCCAA77" }];
	return encode(m);
}
function plan(m, radio, restore = false) {
	const file = encode(m), base = file.clone();
	settingsForWrite(file.bytes, radio.bytes, m, { fromRadio: !restore, stockAes: false });
	finishPrivacyWrite(file.bytes, radio.bytes, m, { restricted: !restore, restore, incoming: decodeArea(base.bytes).entries });
	m.base = base;
	return file;
}
const ids = (image) => decode(image).channels.map((c) => c.dmrPrivacyKey);

test("redacted and repeated edits retain installed keys and BP values, explicit Off affects one channel", async () => {
	let radio = sample();
	const masked = fromBytes(secretFreeBytes(radio)).image;
	putArea(masked.bytes, []);
	masked.bytes.set(new TextEncoder().encode("PUB1"), KV_ADDR + 12);
	const conn = { image: masked, imageRestricted: true };
	await assert.rejects(writeBaseline(conn, async () => masked), /Unlock/);
	assert.equal(conn.imageRestricted, true);
	const m = decode(masked);
	for (const name of ["Red", "Blue"]) {
		m.channels[0].name = name;
		radio = plan(m, radio);
		assert.deepEqual(ids(radio), [1, 255, 9]);
		assert.deepEqual(ids(m.base), [0, 0, 9]);
		assert.equal(decode(m.base).keyring.length, 0);
		assert.equal(decode(radio).keyring[0].key, "DDBBCCAA77");
	}
	m.channels[1].dmrPrivacy = DMR_PRIV.off;
	radio = plan(m, radio);
	assert.deepEqual(ids(radio), [1, 0, 9]);
	assert.equal(decode(radio).channels[1].dmrPrivacy, DMR_PRIV.off);
});

test("paired files match, BIN and both CSV exports omit key material, restore works on an empty radio", async () => {
	const img = sample(), m = decode(img);
	const bin = saveBytes(publicCodeplug(img));
	const opened = fromBytes(bin).image;
	assert.deepEqual(ids(opened), [1, 255, 9]);
	assert.equal(decode(opened).keyring.length, 0);
	assert.ok(!Buffer.from(bin).includes(Buffer.from("DDBBCCAA77", "hex")));
	assert.doesNotMatch(exportTable(m, "channels") + exportDmrPrivacy(m), /DDBBCCAA77/i);
	const backup = await encryptBackup(saveBytes(img), "synthetic test only");
	const full = fromBytes(await decryptBackup(backup, "synthetic test only")).image;
	checkCompanion(full, opened);
	const restored = plan(decode(full), encode(empty()), true);
	assert.deepEqual(ids(restored), [1, 255, 9]);
	assert.equal(decode(restored).keyring[0].key, "DDBBCCAA77");
	opened.bytes[channelAddr(2) + 0x36] = 8;
	assert.throws(() => checkCompanion(full, opened), /companion/);
});

test("missing, conflicting and unrelated installed key references", () => {
	const full = sample(), bin = publicCodeplug(full);
	assert.equal(missingReference(decode(bin).channels, bin.bytes).number, 3);
	assert.throws(() => plan(decode(bin), encode(empty())), /reference/);
	const other = decode(full);
	other.keyring[0].key = "0123456789";
	assert.throws(() => plan(decode(full), encode(other), true), /Conflicting/);
	other.keyring[0].id = 12;
	const restored = plan(decode(full), encode(other), true);
	assert.deepEqual(decode(restored).keyring.map((k) => k.id).sort((a, b) => a - b), [9, 12]);
});
