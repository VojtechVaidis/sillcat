(function () {
  "use strict";

  const W = 240, H = 240;
  const SIZE = W * H;
  const MAX_UNDO = 20;

  function rgb(hex) {
    return [
      parseInt(hex.slice(1, 3), 16),
      parseInt(hex.slice(3, 5), 16),
      parseInt(hex.slice(5, 7), 16)
    ];
  }

  function create(canvas) {
    const S = window.SCENE;
    const palette = S.drawPalette.map(rgb);
    const px = new Uint8Array(SIZE);
    const history = [];
    const ctx = canvas.getContext("2d");

    canvas.width = W;
    canvas.height = H;
    canvas.style.touchAction = "none";

    let color = 0;
    let brush = 4;
    let activeId = null;
    let last = null;
    let dx0 = W, dy0 = H, dx1 = -1, dy1 = -1;

    function mark(x, y) {
      if (x < dx0) dx0 = x;
      if (y < dy0) dy0 = y;
      if (x > dx1) dx1 = x;
      if (y > dy1) dy1 = y;
    }

    function render(x, y, w, h) {
      if (w <= 0 || h <= 0) return;
      const img = ctx.createImageData(w, h);
      const d = img.data;
      for (let j = 0; j < h; j++) {
        const row = (y + j) * W + x;
        for (let i = 0; i < w; i++) {
          const col = palette[px[row + i]] || palette[0];
          const o = (j * w + i) * 4;
          d[o] = col[0];
          d[o + 1] = col[1];
          d[o + 2] = col[2];
          d[o + 3] = 255;
        }
      }
      ctx.putImageData(img, x, y);
    }

    function flush() {
      if (dx1 < dx0 || dy1 < dy0) return;
      render(dx0, dy0, dx1 - dx0 + 1, dy1 - dy0 + 1);
      dx0 = W;
      dy0 = H;
      dx1 = -1;
      dy1 = -1;
    }

    function stamp(cx, cy) {
      const r = brush / 2;
      const rr = r * r;
      const x0 = Math.max(0, Math.ceil(cx - r));
      const x1 = Math.min(W - 1, Math.floor(cx + r));
      const y0 = Math.max(0, Math.ceil(cy - r));
      const y1 = Math.min(H - 1, Math.floor(cy + r));
      for (let y = y0; y <= y1; y++) {
        for (let x = x0; x <= x1; x++) {
          const dx = x - cx;
          const dy = y - cy;
          if (dx * dx + dy * dy > rr) continue;
          px[y * W + x] = color;
          mark(x, y);
        }
      }
    }

    // Brush smaller than a pixel still needs its centre stamped.
    function dot(x, y) {
      if (brush <= 1) {
        px[y * W + x] = color;
        mark(x, y);
        return;
      }
      stamp(x, y);
    }

    function line(x0, y0, x1, y1) {
      const adx = Math.abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
      const ady = -Math.abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
      let err = adx + ady;
      for (;;) {
        dot(x0, y0);
        if (x0 === x1 && y0 === y1) break;
        const e2 = 2 * err;
        if (e2 >= ady) {
          err += ady;
          x0 += sx;
        }
        if (e2 <= adx) {
          err += adx;
          y0 += sy;
        }
      }
    }

    function pos(e) {
      const r = canvas.getBoundingClientRect();
      if (!r.width || !r.height) return { x: 0, y: 0 };
      let x = Math.floor((e.clientX - r.left) * W / r.width);
      let y = Math.floor((e.clientY - r.top) * H / r.height);
      if (x < 0) x = 0;
      if (y < 0) y = 0;
      if (x >= W) x = W - 1;
      if (y >= H) y = H - 1;
      return { x: x, y: y };
    }

    function snapshot() {
      history.push(px.slice());
      if (history.length > MAX_UNDO) history.shift();
    }

    function emit() {
      canvas.dispatchEvent(new Event("change"));
    }

    function onDown(e) {
      if (activeId !== null) return;
      if (e.pointerType === "touch" && e.isPrimary === false) return;
      activeId = e.pointerId;
      if (canvas.setPointerCapture) {
        try {
          canvas.setPointerCapture(e.pointerId);
        } catch (_) {}
      }
      if (e.preventDefault) e.preventDefault();
      snapshot();
      const p = pos(e);
      last = p;
      dot(p.x, p.y);
      flush();
    }

    function onMove(e) {
      if (e.pointerId !== activeId) return;
      const evs = e.getCoalescedEvents ? e.getCoalescedEvents() : null;
      const list = evs && evs.length ? evs : [e];
      for (let i = 0; i < list.length; i++) {
        const p = pos(list[i]);
        if (last) line(last.x, last.y, p.x, p.y);
        else dot(p.x, p.y);
        last = p;
      }
      flush();
    }

    function onUp(e) {
      if (e.pointerId !== activeId) return;
      if (canvas.releasePointerCapture) {
        try {
          canvas.releasePointerCapture(e.pointerId);
        } catch (_) {}
      }
      activeId = null;
      last = null;
      flush();
      emit();
    }

    canvas.addEventListener("pointerdown", onDown);
    canvas.addEventListener("pointermove", onMove);
    canvas.addEventListener("pointerup", onUp);
    canvas.addEventListener("pointercancel", onUp);

    render(0, 0, W, H);

    function undo() {
      if (!history.length) return;
      const prev = history.pop();
      let x0 = W, y0 = H, x1 = -1, y1 = -1;
      for (let i = 0; i < SIZE; i++) {
        if (px[i] === prev[i]) continue;
        const x = i % W, y = (i / W) | 0;
        if (x < x0) x0 = x;
        if (y < y0) y0 = y;
        if (x > x1) x1 = x;
        if (y > y1) y1 = y;
      }
      px.set(prev);
      if (x1 >= x0 && y1 >= y0) render(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
      emit();
    }

    function clear() {
      snapshot();
      px.fill(0);
      render(0, 0, W, H);
      emit();
    }

    function isEmpty() {
      for (let i = 0; i < SIZE; i++) {
        if (px[i] !== 0) return false;
      }
      return true;
    }

    function bytes() {
      const out = new Uint8Array(SIZE / 2);
      for (let i = 0; i < out.length; i++) {
        out[i] = (px[i * 2] << 4) | px[i * 2 + 1];
      }
      return out;
    }

    return {
      setColor: function (i) {
        color = i & 15;
      },
      setSize: function (pxSize) {
        brush = Math.max(1, Math.round(pxSize));
      },
      undo: undo,
      clear: clear,
      isEmpty: isEmpty,
      bytes: bytes
    };
  }

  window.SillcatDraw = { create: create };
})();
