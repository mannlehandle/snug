// Flashes Snug over Web Serial. Before writing it checks the chip, the storage
// layout and which reader the installed firmware was built for. Books and
// settings are not touched.
const SECTOR = 0x1000;
// Standard CrossPoint 16 MB layout: [type, subtype, offset, size]. Anything else is refused.
const TWO_SLOTS = {
  table: [
    [1, 0x02, 0x9000, 0x5000],
    [1, 0x00, 0xe000, 0x2000],
    [0, 0x10, 0x10000, 0x640000],
    [0, 0x11, 0x650000, 0x640000],
    [1, 0x82, 0xc90000, 0x360000],
    [1, 0x03, 0xff0000, 0x10000],
  ],
  otadata: 0xe000,
  slots: [0x10000, 0x650000],
  slotSize: 0x640000,
};
// The layout Xteink ships on the X4 Classic, which CrossPoint leaves in place.
const X4C_STOCK = {
  table: [
    [1, 0x02, 0x9000, 0x5000],
    [1, 0x00, 0xe000, 0x2000],
    [0, 0x10, 0x10000, 0x7e0000],
    [0, 0x11, 0x7f0000, 0x7e0000],
    [1, 0x82, 0xfd0000, 0x14000],
    [1, 0x03, 0xfe4000, 0x1c000],
  ],
  otadata: 0xe000,
  slots: [0x10000, 0x7f0000],
  slotSize: 0x7e0000,
};
// The Picco keeps BOOX's layout. Its one app slot is written in place, and the
// recovery app, boot selector and bootloader are left alone.
const PICCO = {
  table: [
    [1, 0x02, 0x9000, 0xc000],
    [1, 0x00, 0x15000, 0x2000],
    [0, 0x00, 0x20000, 0xc0000],
    [0, 0x10, 0xe0000, 0xe70000],
    [1, 0x82, 0xf50000, 0x80000],
    [1, 0x03, 0xfd0000, 0x10000],
  ],
  otadata: 0x15000,  // read, never written
  slots: [0xe0000],
  slotSize: 0xe70000,
};
const S3 = { id: 9, name: 'ESP32-S3' };
const C3 = { id: 5, name: 'ESP32-C3' };
// Keys are the board names CrossPoint stores in its firmware.
export const BOARDS = {
  eego_a4: { name: 'EEGO A4', note: 'A4 or A4 Lite', chip: S3, layouts: [TWO_SLOTS] },
  x4c: { name: 'Xteink X4 Classic', note: 'The button-only X4 with USB Drive mode', chip: S3, layouts: [TWO_SLOTS, X4C_STOCK] },
  picco: { name: 'BOOX Picco', note: 'Also sold as BOOX Tiles', chip: S3, layouts: [PICCO] },
  x4: { name: 'Xteink X3 or original X4', note: 'Not the X4 Classic or X4 Pro', chip: C3, layouts: [TWO_SLOTS] },
};
// A reader with one app slot has no spare copy to fall back on.
export const hasSpare = (board) => BOARDS[board].layouts[0].slots.length > 1;
const MAGIC = 'CROSSPOINT-BOARD-V1:';
const latin1 = new TextDecoder('latin1');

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

export function layoutMatches(table, rows) {
  for (let i = 0; i < rows.length; i++) {
    const at = i * 32;
    const [type, subtype, offset, size] = rows[i];
    if (table[at] !== 0xaa || table[at + 1] !== 0x50 || table[at + 2] !== type || table[at + 3] !== subtype) return false;
    if (u32(table, at + 4) !== offset || u32(table, at + 8) !== size) return false;
  }
  const next = table[rows.length * 32];
  return next === 0xeb || next === 0xff;  // checksum row or blank: no further partitions
}

// The board named in a stretch of firmware, or '' when there is none.
function boardIn(bytes) {
  const text = latin1.decode(bytes);
  const at = text.indexOf(MAGIC);
  const end = at < 0 ? -1 : text.indexOf(';', at);
  return end < 0 ? '' : text.slice(at + MAGIC.length, end).slice(0, 23);
}

// Reads the installed firmware until it names its board. '' when it never does,
// as with stock firmware.
export async function installedBoard(read, slot, slotSize, report = () => {}) {
  const head = await read(slot, SECTOR);
  if (head[0] !== 0xe9) return '';
  let end = 24;
  for (let i = 0; i < head[1]; i++) {
    end += 8 + u32(await read(slot + end, 8), 4);
    if (end + 8 > slotSize) return '';
  }
  // The name sits about 2.2 MB in, so start there and wrap round to the front.
  const STEP = 0x20000;
  const OVERLAP = 64;
  const start = Math.min(0x220000, Math.floor(end / 2 / STEP) * STEP);
  const offsets = [];
  for (let at = start; at < end; at += STEP) offsets.push(at);
  for (let at = 0; at < start; at += STEP) offsets.push(at);
  for (let i = 0; i < offsets.length; i++) {
    report(i / offsets.length);
    const size = Math.min(STEP + OVERLAP, slotSize - offsets[i]);
    const board = boardIn(await read(slot + offsets[i], size));
    if (board) return board;
  }
  return '';
}

const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');

// Throws a sentence for the person when the file is not a whole image for this board.
export async function checkImage(data, board, sha256) {
  const { name, chip, layouts } = BOARDS[board];
  if (data.length < 0x10000 || data[0] !== 0xe9) throw new Error("That isn't a firmware file.");
  if (data.length > layouts[0].slotSize) throw new Error(`That file is too big for the ${name}. Is it a “factory” image?`);
  if ((data[12] | (data[13] << 8)) !== chip.id) throw new Error('That firmware is for a different chip.');
  if (!(data[23] & 1)) throw new Error('That firmware has no checksum, so it can’t be checked.');
  const sum = hex(await crypto.subtle.digest('SHA-256', data.subarray(0, data.length - 32)));
  if (sum !== hex(data.slice(-32))) throw new Error('That file is damaged or incomplete. Download it again.');
  if (sha256 && hex(await crypto.subtle.digest('SHA-256', data)) !== sha256) {
    throw new Error('The download doesn’t match the published file. Reload the page and try again.');
  }
  const found = boardIn(data);
  if (found !== board) {
    throw new Error(found ? `That firmware is for a different reader (${BOARDS[found]?.name || found}).` : `That firmware doesn’t say it’s for the ${name}.`);
  }
}

// esptool-js leaves the ESP32-S3's watchdogs running over USB, and they can restart
// the chip partway through. Espressif's own esptool stops them on connecting, as here.
async function stopWatchdogs(loader) {
  if (loader.chip?.CHIP_NAME !== S3.name || loader.syncStubDetected) return;
  if (!(await loader.chip.usesUsbJtagSerial(loader))) return;
  const RTC = 0x60008000;
  await loader.writeReg(RTC + 0xb0, 0x50d83aa1);  // unlock the RTC watchdog
  await loader.writeReg(RTC + 0x98, 0);
  await loader.writeReg(RTC + 0xb0, 0);
  await loader.writeReg(RTC + 0xb8, 0x8f1d312a);  // unlock the super watchdog
  const config = await loader.readReg(RTC + 0xb4);
  await loader.writeReg(RTC + 0xb4, (config | 0x80000000) >>> 0);  // feed it automatically
  await loader.writeReg(RTC + 0xb8, 0);
}

// on.step(index), on.progress(0..1). `sure` skips the refusal when the installed
// firmware doesn't name its reader; a firmware that names another one is always refused.
export async function flash(port, data, board, { ESPLoader, Transport }, on, sure = false) {
  const { name, chip, layouts } = BOARDS[board];
  const spare = hasSpare(board);
  const transport = new Transport(port, false);
  let loader;
  let wrote = false;
  let finished = false;
  try {
    on.step(0);
    loader = new ESPLoader({ transport, baudrate: 921600, romBaudrate: 115200, enableTracing: false });
    const detectChip = loader.detectChip.bind(loader);
    loader.detectChip = async (mode) => {
      await detectChip(mode);
      await stopWatchdogs(loader);
    };
    await loader.main();
    const read = (at, size) => loader.readFlash(at, size);
    if (loader.chip?.CHIP_NAME !== chip.name) throw new Error(`The connected device isn’t the ${name}. Nothing was changed.`);
    const table = await read(0x8000, SECTOR);
    const layout = layouts.find((candidate) => layoutMatches(table, candidate.table));
    if (!layout) {
      throw new Error(`This device’s storage isn’t laid out like the ${name}’s. Nothing was changed.`);
    }
    // One slot is rewritten in place; with two, the spare one is written and then selected.
    const boot = readBootChoice(await read(layout.otadata, 2 * SECTOR));
    if (!spare && !boot.seq) throw new Error(`This ${name} is set to start its recovery app, so new firmware wouldn’t run. Nothing was changed.`);
    const active = layout.slots[spare ? boot.active : 0];
    const installed = await installedBoard(read, active, layout.slotSize, on.progress);
    on.progress(0);
    if (installed && installed !== board) {
      throw new Error(`This reader’s firmware says it’s the ${BOARDS[installed]?.name || installed}, not the ${name}. Nothing was changed.`);
    }
    if (!installed && !sure) {
      const error = new Error(`I can’t tell which reader this is from the firmware on it. Nothing was changed. If you’re certain it’s the ${name}, tick the new box and try again.`);
      error.unknownBoard = true;
      throw error;
    }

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
    await write(data, spare ? layout.slots[boot.target] : active, (_, done, total) => on.progress(done / total));

    on.step(2);
    if (spare) {
      await write(bootEntry(boot.nextSeq), layout.otadata + boot.nextSector * SECTOR);
      const after = readBootChoice(await read(layout.otadata, 2 * SECTOR));
      if (after.seq !== boot.nextSeq || after.active !== boot.target) {
        throw new Error('The boot selector didn’t save.');
      }
    }

    finished = true;
    on.step(3);
    await loader.after('hard_reset');
  } catch (e) {
    const silent = !wrote && /No serial data|Serial data stream|Failed to connect/.test(e?.message);
    const error = silent
      ? new Error('The reader stopped answering. Nothing was changed. Unplug it, wake it, plug it back in and try again.', { cause: e })
      : e;
    error.wrote = wrote;
    error.finished = finished;
    throw error;
  } finally {
    await transport.disconnect().catch(() => {});
  }
}
