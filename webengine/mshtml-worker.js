'use strict';
/* A thread of mshtml's page process that carries messages between the page's script and the app through a file both have
 * open: the page's process is in Chromium's sandbox, where only a thread like this may use a file directly, and only one of
 * the page's own private ones (the browser's process opens it for us; the app gets it by its name in the engine's folder).
 *
 * The file has a number for each side (0, or a new one whenever it goes to sleep and has to be rung through Electron's own
 * process), the number of the app's last message that went through Electron's process instead, as it was too large or no
 * record was free, and SLOTS records for each direction. A record is its number, the message's number, the message's size, the last
 * record its sender had from the other side, a sum over everything, 0, and the message. */
const SLOTS = 8, SLOT = 65536, HEAD = 24, FILE = 4096, APP_SLEEPS = 0, PAGE_SLEEPS = 64, APP_SLOW = 128;
/* the memory shared with mshtml-page.js: numbers, then the slots to us, then those from us */
const KICK = 0, SEEN = 1, RUNNING = 2, OUT = 3, DONE = 4, IN = 5, WAITING = 6, APP = 7, NAPPING = 8, EVENTS = 9, ELSEWHERE = 10, SHARED = 4096;
/* ms: without a message we first look all the time, then in naps, as who runs all the time waits longest for its next turn when
 * there is more to do than processors, then in longer and longer ones, and then sleep until we are rung, which takes a while */
const SPIN = 0.05, NAPS = [[10, 0.02], [60, 0.25], [400, 1]], PATIENCE = 400;

self.onmessage = async event => {
  try {
    const memory = event.data, c = new Int32Array(memory, 0, 16), root = await navigator.storage.getDirectory();
    const file = await (await root.getFileHandle('messages', { create: true })).createSyncAccessHandle();
    file.truncate(FILE + 2 * SLOTS * SLOT);
    const number = new Int32Array(1);
    const flag = v => { number[0] = v; file.write(number, { at: PAGE_SLEEPS }); };
    let sleeps = 1;
    flag(sleeps);
    self.postMessage('open');

    /* the page's thread sleeps until something changes */
    const tell = () => { Atomics.add(c, EVENTS, 1); Atomics.notify(c, EVENTS); };
    /* the next record from the app, if it is there and complete */
    const take = () => {
      const k = c[IN] + 1, index = k % SLOTS, at = SHARED + index * SLOT, from = FILE + index * SLOT;
      const head = new Int32Array(memory, at, 6);
      if (file.read(new Uint8Array(memory, at, 512), { at: from }) < 512 || head[0] !== k) return false;
      const size = head[2];
      if (size < 0 || size > SLOT - HEAD) return false;
      if (size > 512 - HEAD) file.read(new Uint8Array(memory, at + 512, HEAD + size - 512), { at: from + 512 });
      let sum = Math.imul(Math.imul(Math.imul(head[0], 31) + head[1], 31) + head[2], 31) + head[3] | 0;
      const words = new Int32Array(memory, at + HEAD, size + 3 >> 2);
      for (let i = 0; i < words.length; i++) sum = Math.imul(sum, 31) + words[i] | 0;
      if (sum !== head[4]) return false;      /* still being written */
      Atomics.store(c, IN, k);
      tell();
      if (!Atomics.load(c, WAITING)) self.postMessage('message');
      return true;
    };
    /* a message that doesn't come this way */
    const elsewhere = () => {
      file.read(number, { at: APP_SLOW });
      if (number[0] !== c[ELSEWHERE]) { Atomics.store(c, ELSEWHERE, number[0]); tell(); }
    };
    const give = () => {
      let any = false;
      while (c[DONE] !== Atomics.load(c, OUT)) {
        const k = c[DONE] + 1, index = SLOTS + k % SLOTS, at = SHARED + index * SLOT;
        file.write(new Uint8Array(memory, at, HEAD + (new Int32Array(memory, at, 3)[2] + 3 & ~3)), { at: FILE + index * SLOT });
        file.read(number, { at: APP_SLEEPS });
        Atomics.store(c, APP, number[0]);
        Atomics.store(c, DONE, k);
        tell();
        any = true;
      }
      return any;
    };

    for (;;) {
      for (let last = performance.now(); ;) {
        const kick = Atomics.load(c, KICK);
        if (give() | take()) { last = performance.now(); continue; }
        elsewhere();
        const idle = performance.now() - last;
        if (idle > PATIENCE) break;
        if (idle > SPIN) { Atomics.store(c, NAPPING, 1); Atomics.wait(c, KICK, kick, NAPS.find(n => idle <= n[0])[1]); Atomics.store(c, NAPPING, 0); }
      }
      /* what comes after a last look finds us asleep */
      const kick = Atomics.load(c, KICK);
      if (!(sleeps = sleeps + 1 | 0)) sleeps = 1;
      flag(sleeps);
      if (!(give() | take())) {
        Atomics.store(c, SEEN, kick);
        Atomics.store(c, RUNNING, 0);
        tell();
        Atomics.wait(c, KICK, kick);
        Atomics.store(c, RUNNING, 1);
      }
      flag(0);
    }
  } catch (e) { self.postMessage('error ' + (e && e.stack || e)); }
};
