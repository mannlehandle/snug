// Flashes an EEGO A4 over Web Serial. Writes the app slot that is NOT in use,
// checks it, and only then points the boot selector at it, so a cable pulled
// halfway leaves the old firmware bootable. Books and settings are not touched.
const SECTOR = 0x1000;
const CHIP_S3 = 9;
export const BOARD = 'eego_a4';
// Standard CrossPoint 16 MB layout. Anything else is refused.
const LAYOUT = [
  [1, 0x02, 0x9000, 0x5000],
  [1, 0x00, 0xe000, 0x2000],
  [0, 0x10, 0x10000, 0x640000],
  [0, 0x11, 0x650000, 0x640000],
  [1, 0x82, 0xc90000, 0x360000],
  [1, 0x03, 0xff0000, 0x10000],
];
const OTADATA = 0xe000;
const SLOTS = [0x10000, 0x650000];
const SLOT_SIZE = 0x640000;

const u32 = (b, o) => new DataView(b.buffer, b.byteOffset, b.byteLength).getUint32(o, true);
const put32 = (b, o, v) => new DataView(b.buffer, b.byteOffset, b.byteLength).setUint32(o, v, true);

// esp_rom_crc32_le(UINT32_MAX, seq, 4), as the bootloader checks it.
export function seqCrc(seq) {
  let crc = 0;
  for (let i = 0; i < 4; i++) {
    crc ^= (seq >>> (8 * i)) & 0xff;
    for (let j = 0; j < 8; j++) crc = crc & 1 ? (crc >>> 1) ^ 0xedb88320 : crc >>> 1;
  }
  return ~crc >>> 0;
}

export function readBootChoice(ota) {
  let seq = 0;
  let sector = -1;
  for (const i of [0, 1]) {
    const at = i * SECTOR;
    const s = u32(ota, at);
    const state = u32(ota, at + 0x18);
    const usable = s !== 0 && s !== 0xffffffff && u32(ota, at + 0x1c) === seqCrc(s) && state !== 3 && state !== 4;
    if (usable && s > seq) [seq, sector] = [s, i];
  }
  const active = seq ? (seq - 1) % 2 : 0;
  // Next number that selects the other slot; written to the other sector.
  return { seq, active, target: 1 - active, nextSeq: seq ? seq + 1 : 2, nextSector: sector === 0 ? 1 : 0 };
}

export function bootEntry(seq) {
  const out = new Uint8Array(SECTOR).fill(0xff);
  put32(out, 0, seq);
  put32(out, 0x18, 0);  // new: the bootloader may roll back if it never starts
  put32(out, 0x1c, seqCrc(seq));
  return out;
}

export function layoutMatches(table) {
  for (let i = 0; i < LAYOUT.length; i++) {
    const at = i * 32;
    const [type, subtype, offset, size] = LAYOUT[i];
    if (table[at] !== 0xaa || table[at + 1] !== 0x50 || table[at + 2] !== type || table[at + 3] !== subtype) return false;
    if (u32(table, at + 4) !== offset || u32(table, at + 8) !== size) return false;
  }
  const end = LAYOUT.length * 32;
  const next = table[end];
  return next === 0xeb || next === 0xff;  // checksum row or blank: no further partitions
}

const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');

// Throws a sentence for the reader when the file is not a whole EEGO A4 image.
export async function checkImage(data, sha256) {
  if (data.length < 0x10000 || data[0] !== 0xe9) throw new Error("That isn't a firmware file.");
  if (data.length > SLOT_SIZE) throw new Error('That file is too big for the A4. Is it a “factory” image?');
  if ((data[12] | (data[13] << 8)) !== CHIP_S3) throw new Error('That firmware is for a different chip.');
  if (!(data[23] & 1)) throw new Error('That firmware has no checksum, so it can’t be checked.');
  const sum = hex(await crypto.subtle.digest('SHA-256', data.subarray(0, data.length - 32)));
  if (sum !== hex(data.slice(-32))) throw new Error('That file is damaged or incomplete. Download it again.');
  if (sha256 && hex(await crypto.subtle.digest('SHA-256', data)) !== sha256) {
    throw new Error('The download doesn’t match the published file. Reload the page and try again.');
  }
  const magic = 'CROSSPOINT-BOARD-V1:';
  const text = new TextDecoder('latin1').decode(data);
  const at = text.indexOf(magic);
  const board = at < 0 ? '' : text.slice(at + magic.length, text.indexOf(';', at)).slice(0, 23);
  if (board !== BOARD) {
    throw new Error(board ? `That firmware is for a different reader (${board}).` : "That firmware doesn't say it's for the EEGO A4.");
  }
}

// on.step(index), on.progress(0..1)
export async function flash(port, data, { ESPLoader, Transport }, on) {
  const transport = new Transport(port, false);
  let loader;
  let wrote = false;
  try {
    on.step(0);
    loader = new ESPLoader({ transport, baudrate: 921600, romBaudrate: 115200, enableTracing: false });
    await loader.main();
    if (loader.chip?.CHIP_NAME !== 'ESP32-S3') throw new Error('The connected device isn’t an EEGO A4. Nothing was changed.');
    if (!layoutMatches(await loader.readFlash(0x8000, SECTOR))) {
      throw new Error('This device’s storage isn’t laid out like a CrossPoint EEGO A4. Nothing was changed.');
    }
    const boot = readBootChoice(await loader.readFlash(OTADATA, 2 * SECTOR));

    on.step(1);
    wrote = true;
    const write = (bytes, address, report) =>
      loader.writeFlash({
        fileArray: [{ data: bytes, address }],
        flashSize: 'keep', flashMode: 'keep', flashFreq: 'keep',
        eraseAll: false, compress: true,
        reportProgress: report,
      });
    // writeFlash compares the chip's own checksum of the written area and throws on a mismatch.
    await write(data, SLOTS[boot.target], (_, done, total) => on.progress(done / total));

    on.step(2);
    await write(bootEntry(boot.nextSeq), OTADATA + boot.nextSector * SECTOR);
    const after = readBootChoice(await loader.readFlash(OTADATA, 2 * SECTOR));
    if (after.seq !== boot.nextSeq || after.active !== boot.target) {
      throw new Error('The boot selector didn’t save.');
    }

    on.step(3);
    await loader.after('hard_reset');
  } catch (error) {
    error.wrote = wrote;
    throw error;
  } finally {
    await transport.disconnect().catch(() => {});
  }
}
