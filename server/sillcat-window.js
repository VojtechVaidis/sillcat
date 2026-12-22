(function () {
  "use strict";

  const W = 240;
  const FONT = '"Barlow","Trebuchet MS",system-ui,sans-serif';
  const WEEKDAYS = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
  const MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];

  function font(size) {
    return "700 " + size + "px " + FONT;
  }

  function bands(c, cols, h) {
    const n = cols.length;
    cols.forEach(function (k, i) {
      c.fillStyle = k;
      c.fillRect(0, Math.floor(i * h / n), W, Math.ceil(h / n) + 1);
    });
  }

  function disc(c, x, y, r, k) {
    c.fillStyle = k;
    for (let j = -r; j <= r; j += 4) {
      for (let i = -r; i <= r; i += 4) {
        if (i * i + j * j <= r * r) c.fillRect(x + i, y + j, 4, 4);
      }
    }
  }

  function hills(c, a, b) {
    for (let x = 0; x < W; x += 4) {
      let h = Math.round((26 + 12 * Math.sin(x / 34)) / 4) * 4;
      c.fillStyle = a;
      c.fillRect(x, 196 - h, 4, 60);
      h = Math.round((12 + 8 * Math.sin(x / 22 + 2)) / 4) * 4;
      c.fillStyle = b;
      c.fillRect(x, 204 - h, 4, 60);
    }
  }

  function sill(c, a, b) {
    c.fillStyle = a;
    c.fillRect(0, 208, W, 32);
    c.fillStyle = b;
    c.fillRect(0, 208, W, 4);
  }

  function text(c, s, x, y, size, color, align) {
    c.font = font(size);
    c.textAlign = align || "center";
    c.fillStyle = color;
    c.fillText(s, x, y);
  }

  function spr(c, rows, x, y, s, flip) {
    const pal = window.SCENE.spriteColors;
    rows.forEach(function (row, j) {
      for (let i = 0; i < row.length; i++) {
        const k = pal[row[i]];
        if (!k) continue;
        c.fillStyle = k;
        c.fillRect(x + (flip ? row.length - 1 - i : i) * s, y + j * s, s, s);
      }
    });
  }

  // Hearts rising behind a message, similar to heartAt in scene_logic.h.
  function hearts(c, ms) {
    for (let i = 0; i < 9; i++) {
      const h = (i + 1) * 7919 % 1009, cell = 3 + i % 3;
      const way = (ms % 3600000 * (cell * 7 + h % 5) / 1000 + h * 3) % 280;
      const sway = Math.floor(ms / 160 + h) % 24;
      spr(c, window.SCENE.sprites.heart, i * 26 + h % 8 + (sway < 12 ? sway : 24 - sway) - 6, Math.floor(240 - way), cell);
    }
  }

  function phaseAt(hour) {
    if (hour >= 7 && hour < 10) return "morning";
    if (hour >= 10 && hour < 17) return "day";
    if (hour >= 17 && hour < 22) return "evening";
    return "night";
  }

  function toDate(now) {
    if (now instanceof Date) return now;
    if (typeof now === "number") return new Date(now);
    return new Date();
  }

  // Mixes two colours, amount 0 to 255.
  function mix(color, tint, amount) {
    const a = rgb(color), b = rgb(tint);
    return "#" + a.map(function (v, i) {
      return Math.round(v + (b[i] - v) * amount / 255).toString(16).padStart(2, "0");
    }).join("");
  }

  const PHASES = ["morning", "day", "evening", "night"];

  function brightness(color) {
    const v = rgb(color);
    return v[0] * 3 + v[1] * 6 + v[2];
  }

  // The colours and the place of the sun or the moon at this time. The same rules as in scene_logic.h.
  function skyAt(phaseName, now) {
    let minute = now.getHours() * 60 + now.getMinutes();
    if (phaseAt(now.getHours()) !== phaseName) minute = { morning: 510, day: 810, evening: 1230, night: 60 }[phaseName];
    const S = window.SCENE, ph = S.phases[phaseName];
    const next = S.phases[PHASES[(PHASES.indexOf(phaseName) + 1) % 4]];
    let amount = 0;
    [420, 600, 1020, 1320].forEach(function (end) {
      if (minute < end && minute >= end - 60) amount = (minute - end + 60) * 255 / 60;
    });
    const day = minute >= 420 && minute < 1320;
    const part = day ? (minute - 420) / 900 : (minute + 120) % 1440 / 540;
    const look = { disc: ph.disc, discR: ph.discR, discX: Math.floor(20 + 200 * part),
      discY: Math.floor(176 - 56 * Math.sin(Math.PI * part)), stars: phaseName === "night" && amount < 100 };
    ["hillBack", "hillFront", "sill", "sillEdge"].forEach(function (k) { look[k] = mix(ph[k], next[k], amount); });
    look.sky = ph.sky.map(function (k, i) { return mix(k, next.sky[i], amount); });
    const contrast = function (color) { return Math.abs(brightness(color) - brightness(look.sky[1])); };
    look.text = amount && contrast(next.text) > contrast(ph.text) ? next.text : ph.text;
    return look;
  }

  // Returns the colours it used.
  function landscape(c, phaseName, weatherName, now) {
    const ph = skyAt(phaseName, now);
    const night = phaseName === "night";
    const weather = window.SCENE.weathers.find(function (w) { return w.name === weatherName; }) || window.SCENE.weathers[0];
    const tint = night ? weather.night : weather.day;
    bands(c, ph.sky.map(function (k) { return mix(k, tint, weather.sky); }), 208);
    if (weather.name === "clear") {
      if (ph.stars) {
        const beat = Math.floor(now.getTime() / 350);
        const off = beat % 2 ? (beat * 7919 % 1009) % 7 : 7;  // now and then one goes out for a moment
        c.fillStyle = "#ffe9a8";
        [[20, 26], [60, 110], [104, 120], [222, 30], [150, 104], [210, 140], [24, 84]].forEach(function (p, i) {
          if (i !== off) c.fillRect(p[0], p[1], 4, 4);
        });
      }
      if (night) moon(c, ph);
      else disc(c, ph.discX, ph.discY, ph.discR, ph.disc);
    }
    hills(c, mix(ph.hillBack, tint, weather.hills), mix(ph.hillFront, tint, weather.hills));
    sill(c, ph.sill, ph.sillEdge);
    return ph;
  }

  // The disc without the part covered by a second one, so the sky stays under it.
  function moon(c, ph) {
    const r = ph.discR, q = r - 2;
    c.fillStyle = ph.disc;
    for (let j = -r; j <= r; j += 4) {
      for (let i = -r; i <= r; i += 4) {
        const a = i - 8, b = j + 6;
        if (i * i + j * j <= r * r && a * a + b * b > q * q) c.fillRect(ph.discX + i, ph.discY + j, 4, 4);
      }
    }
  }

  // Troll mode: a spider runs over whatever is on the screen. Same movement as spider_logic.h.
  const spider = { walk: null, ms: 0 };  // ms: start of the walk, or its end while the spider is away

  function newWalk() {
    const edge = function (a) {
      const scale = 156 / Math.max(Math.abs(Math.cos(a)), Math.abs(Math.sin(a)));
      return { x: 120 + Math.cos(a) * scale, y: 120 + Math.sin(a) * scale };
    };
    const corner = Math.random() < 0.5;
    const from = corner ? Math.PI / 4 + Math.PI / 2 * Math.floor(Math.random() * 4) : 2 * Math.PI * Math.random();
    const a = edge(from), b = edge(from + Math.PI + (corner ? 0 : 1.8 * (Math.random() - 0.5)));
    return {
      x: a.x, y: a.y, dir: Math.atan2(b.y - a.y, b.x - a.x), length: Math.hypot(b.x - a.x, b.y - a.y),
      radius: Math.random() < 0.5 ? 30 + 31 * Math.random() : 0, side: Math.random() < 0.5 ? 1 : -1
    };
  }

  function drawSpider(canvas, now) {
    const c = canvas.getContext("2d");
    const ms = now.getTime();
    const S = window.SCENE;
    if (!spider.walk) {
      if (ms - spider.ms < S.spiderPauseMs) return;
      spider.walk = newWalk();
      spider.ms = ms;
    }
    const w = spider.walk;
    let s = (ms - spider.ms) * 0.18;
    const rows = Math.floor(s / 10) % 2 ? S.sprites.spiderB : S.sprites.spiderA;
    const loop = 2 * Math.PI * w.radius;
    if (s > w.length + loop) {
      spider.walk = null;
      spider.ms = ms;
      return;
    }
    let turn = 0;
    if (s > w.length / 2) {
      if (s < w.length / 2 + loop) {
        turn = (s - w.length / 2) / w.radius;
        s = w.length / 2;
      } else {
        s -= loop;
      }
    }
    const angle = w.dir + w.side * turn, cos = Math.cos(angle), sin = Math.sin(angle);
    const cx = Math.floor(w.x + s * Math.cos(w.dir) + w.side * w.radius * (sin - Math.sin(w.dir)));
    const cy = Math.floor(w.y + s * Math.sin(w.dir) - w.side * w.radius * (cos - Math.cos(w.dir)));
    for (let y = (cy - 34) & ~1; y < cy + 34; y += 2) {
      for (let x = (cx - 34) & ~1; x < cx + 34; x += 2) {
        const dx = x + 1 - cx, dy = y + 1 - cy;
        const row = rows[Math.floor((dy * cos - dx * sin + rows.length) / 2)];
        const color = row && S.spriteColors[row[Math.floor((dx * cos + dy * sin + row.length) / 2)]];
        if (!color) continue;
        c.fillStyle = color;
        c.fillRect(x, y, 2, 2);
      }
    }
  }

  // Winter clothes, when the sprite has them.
  function dressed(name, cold) {
    const sprites = window.SCENE.sprites;
    return cold && sprites[name + "Cold"] || sprites[name];
  }

  function stand(c, rows, x, cell, flip) {
    spr(c, rows, x, 208 - rows.length * cell, cell, flip);
  }

  // Particles of the holidays, similar to dropAt in scene_logic.h.
  function fireworks(c, ms) {
    for (let r = 0; r < 2; r++) {
      const t = ms + r * 1100, h = (Math.floor(t / 2200) * 7919 + r * 31) % 1009, age = t % 2200;
      const cx = 45 + h % 150, cy = 45 + h % 70;
      if (age < 700) {
        c.fillStyle = "#ffd166";
        c.fillRect(cx, 200 - Math.floor((200 - cy) * age / 700), 3, 8);
      } else if (age <= 1900) {
        const far = 48 - (1900 - age) * (1900 - age) / 30000, size = age < 1500 ? 4 : 2;
        c.fillStyle = window.SCENE.confetti[h % 5];
        for (let i = 0; i < 11; i++) {
          const a = i * 2 * Math.PI / 11;
          c.fillRect(Math.round(cx + Math.cos(a) * far), Math.round(cy + Math.sin(a) * far + (age - 700) * (age - 700) / 90000), size, size);
        }
      }
    }
  }

  function fireflies(c, ms) {
    c.fillStyle = window.SCENE.fallColors.firefly;
    for (let i = 0; i < 9; i++) {
      const h = (i + 1) * 7919 % 1009, t = ms + h * 9;
      if (t % 3000 > 1700) continue;
      const dx = Math.floor(t / 90) % 60, dy = Math.floor(t / 140) % 36;
      c.fillRect(i * 25 + (dx < 30 ? dx : 60 - dx), 118 + h % 60 + (dy < 18 ? dy : 36 - dy), 3, 3);
    }
  }

  function falling(c, kind, ms) {
    const S = window.SCENE;
    for (let i = 0; i < 11; i++) {
      const h = (i + 1) * 7919 % 1009;
      const y = Math.floor(ms % 3600000 * (34 + h % 26) / 1000 + h * 5) % 224 - 16;
      const sway = Math.floor(ms / 180 + h) % 12, x = i * 22 + h % 9 + 2 * (sway < 6 ? sway : 12 - sway);
      if (kind === "hearts") {
        spr(c, S.sprites.heart, x, y, 2);
      } else {
        const flat = Math.floor(ms / 300 + i) % 2;
        c.fillStyle = S.fallColors.leaves[i % 5];
        c.fillRect(x, y, flat ? 7 : 4, flat ? 4 : 6);
      }
    }
  }

  function rainbow(c) {
    c.save();
    c.globalAlpha = 0.59;
    for (let y = 100; y < 208; y += 4) {
      for (let x = 0; x < W; x += 4) {
        const k = Math.floor((102 - Math.hypot(x - 118, y - 204)) / 5);
        if (k < 0 || k > 5) continue;
        c.fillStyle = window.SCENE.rainbow[k];
        c.fillRect(x, y, 4, 4);
      }
    }
    c.restore();
  }

  const SHOWS = { bird: 10000, yarn: 6500, star: 900, tail: 3600, lick: 4000, stretch: 2500, catch: 5000, scare: 4500, joy: 3000 };

  // One small show of the cat that sits at x 30, like play in sillcat_window.cpp. False = the cat does not play now.
  function play(c, scene, ms, since, cold, night) {
    const happy = !SHOWS[scene.party] && scene.mood === "happy" && !night;
    const show = happy ? "joy" : scene.party, length = SHOWS[show], S = window.SCENE.sprites;
    if (!length) return false;
    const t = since % (happy ? 20000 : length + 2000);
    if (t >= length) return false;
    const go = function (a, b, from, time) { return Math.floor(a + (b - a) * (t - from) / time); };
    if (scene.party === "star") {
      spr(c, S.meteor, go(210, 40, 0, 900), go(4, 100, 0, 900), 3);
      return false;
    }
    const walk = Math.floor(ms / 100) % 2 ? "walkA" : "walkB";
    let pose = ms % 4000 < 200 ? "blink" : "sit", x = 30, flip = false, lift = 0;
    if (scene.party === "tail") {
      pose = walk;
      flip = Math.floor(t / 220) % 2 === 1;
    } else if (scene.party === "lick") pose = Math.floor(t / 350) % 3 ? "lick" : "blink";
    else if (scene.party === "stretch") pose = "stretch";
    else if (scene.party === "catch") {
      const k = Math.floor(t % 1600 / 50);
      lift = k < 10 ? k * (10 - k) * 2 : 0;
      if (lift) pose = "walkA";
    } else if (show === "joy") {
      const k = Math.floor(t % 1000 / 50);
      lift = k < 10 ? k * (10 - k) * 2 : 0;
      pose = "blink";
      spr(c, S.heart, x + 24, 112 - lift - Math.floor(ms / 120) % 8, 3);
    } else if (scene.party === "scare") {
      if (t < 300) spr(c, S.bolt, 150, 100, 7);
      if (t < 1300) {
        pose = "scared";
        x += Math.floor(t / 50) % 2 * 2;
      } else {
        pose = walk;
        flip = true;
        x -= Math.floor((t - 1300) * 0.18);
      }
    } else if (scene.party === "yarn") {
      const ball = t < 2500 ? go(240, 102, 0, 2500) : 102 + Math.max(0, Math.floor((t - 2900) * 0.09));
      if (t >= 2900) {
        x = Math.min(165, 30 + Math.floor((t - 2900) * 0.06));
        if (x < 165) pose = walk;
      } else if (t >= 2500) pose = "lick";
      spr(c, S.yarn, ball, 180, 4, Math.floor(ball / 14) % 2 === 1);
    } else if (scene.party === "bird") {
      const wings = Math.floor(t / 150) % 2 ? S.birdB : S.birdA;
      if (t < 2000) spr(c, wings, go(240, 186, 0, 2000), go(100, 176, 0, 2000), 4);
      else if (t < 7500) {
        spr(c, S.birdSit, 186, 176 - (t % 900 < 150 ? 6 : 0), 4, Math.floor(t / 1300) % 2 === 1);
        if (t > 4500) {
          x += Math.floor((t - 4500) / 50);
          pose = Math.floor(ms / 250) % 2 ? "walkA" : "walkB";
        }
      } else {
        x = 90;
        spr(c, wings, go(186, 244, 7500, 2500), go(176, 90, 7500, 2500), 4, true);
      }
    }
    const rows = dressed(pose, cold);
    spr(c, rows, x, 208 - rows.length * 5 - lift, 5, flip);
    return true;
  }

  // Rain, snow or confetti. Speeds and sizes as in scene_logic.h.
  function drops(c, kind, ms) {
    const S = window.SCENE;
    for (let i = 0; i < 22; i++) {
      const h = (i + 1) * 7919 % 1009;
      const size = kind === "snow" ? 2 + i % 3 * 2 : 4;  // the near snowflakes are big and fast
      const speed = kind === "rain" ? 260 + h % 80 : kind === "snow" ? 22 + i % 3 * 14 + h % 8 : 34 + h % 26;
      const y = Math.floor(ms % 3600000 * speed / 1000 + h * 5) % 224 - 16;
      const sway = Math.floor(ms / 180 + h) % 12;
      const x = i * 11 + h % 9 + (kind === "rain" ? 0 : sway < 6 ? sway : 12 - sway);
      const height = kind === "rain" ? 12 : kind === "snow" ? size : Math.floor(ms / 200 + i) % 2 ? 6 : 3;
      c.fillStyle = kind === "rain" ? "#a5cbef" : kind === "snow" ? "#ffffff" : S.confetti[i % 5];
      c.fillRect(x, y, kind === "rain" ? 2 : size, Math.min(height, 208 - y));
    }
  }

  // What the weather leaves on the sill, in front of the feet: splashes or a layer of snow.
  function weatherFront(c, scene, ms) {
    if (scene.party === "birthday" || scene.party === "anniversary") return;
    if (scene.weather === "rain" || scene.weather === "storm") {
      c.fillStyle = "#dee3ff";
      for (let i = 0; i < 22; i++) {
        const h = (i + 1) * 7919 % 1009;
        const step = Math.floor(Math.floor(ms % 3600000 * (260 + h % 80) / 1000 + h * 5) % 224 / 14) + 1;
        if (step > 3) continue;
        const x = i * 11 + h % 9, y = 208 - (step === 2 ? 8 : 4);
        c.fillRect(x - step * 2, y, 2, 2);
        c.fillRect(x + step * 2, y, 2, 2);
      }
    } else if (scene.weather === "snow") {
      const wave = [4, 5, 6, 7, 7, 6, 5, 4, 3, 2, 2, 3];
      for (let i = 0; i < 60; i++) {
        const height = wave[(i + Math.floor(i / 12) * 5) % 12] * 2;
        c.fillStyle = "#ffffff";
        c.fillRect(i * 4, 208 - height, 4, height);
        c.fillStyle = "#ced7e6";
        c.fillRect(i * 4, 208, 4, 4);
      }
    }
  }

  function weatherBehind(c, scene, night, ms, since) {
    const sprites = window.SCENE.sprites;
    if (scene.weather !== "clear" && scene.weather !== "fog") {
      const cloud = night ? sprites.cloudNight : sprites.cloud;
      const shift = Math.floor(ms / 300) * 2;
      const a = (shift + 40) % 320 - 76, b = (shift + 200) % 320 - 76;
      spr(c, cloud, a, 102, 4);
      spr(c, cloud, b, 116, 4, true);
      if (scene.weather === "storm" && since % 6000 >= 1000 && since % 6000 < 1250) {
        const first = Math.floor(since / 6000) % 2 === 1;
        spr(c, sprites.bolt, (first ? a : b) + 24, (first ? 102 : 116) + 22, 5);
      }
    }
    if (scene.party === "birthday" || scene.party === "anniversary") drops(c, "confetti", ms);
    else if (scene.party === "fireworks") fireworks(c, ms);
    else if (scene.weather === "rain" || scene.weather === "storm") drops(c, "rain", ms);
    else if (scene.weather === "snow") drops(c, "snow", ms);
    else if (scene.party === "valentine") falling(c, "hearts", ms);
    else if (scene.party === "leaves" && !night) falling(c, "leaves", ms);
  }

  // We two: at a party with a cake, or on a walk with a kiss. Times as in scene_logic.h.
  function drawPair(c, scene, ms, since, cold, wet) {
    const sprites = window.SCENE.sprites;
    let x = 34, y = 0, kiss = since % 12000 < 3500, pose = "pair", flip = false;
    if (scene.party === "visit" || scene.party === "picnic") {
      const t = since % 24000;
      if (t < 5000 || t >= 18000) return false;
      kiss = t >= 9000 && t < 13500;
      x = Math.floor(t < 9000 ? -88 + (t - 5000) * 164 / 4000 : kiss ? 76 : 76 + (t - 13500) * 166 / 4500);
      pose = Math.floor(ms / 200) % 2 ? "pairB" : "pairA";
    } else {
      stand(c, sprites.cake, 152, 5);
      if (scene.party === "anniversary" && !kiss) {  // they dance
        const sway = Math.floor(ms / 100) % 24;
        x += (sway < 12 ? sway : 24 - sway) * 2 - 12;
        y = Math.floor(ms / 175) % 2 * 4;
        pose = Math.floor(ms / 350) % 2 ? "pairB" : "pairA";
        flip = Math.floor(ms / 1400) % 2 === 1;
        spr(c, sprites.note, 120 + sway, 150 - Math.floor(ms / 60) % 40, 4);
      }
    }
    if (kiss && scene.party === "picnic") stand(c, sprites.basket, 166, 5);
    if (wet) spr(c, sprites.umbrella, x + 4, 106, 5);
    spr(c, dressed(kiss ? "kiss" : pose, cold), x, 132 - y, 4, flip);
    if (kiss) spr(c, sprites.heart, x + 26, 108 - Math.floor(ms / 120) % 8, 4);
    return true;
  }

  // opts.scene comes from the server: weather, temp, party, trip, note.
  function drawWindow(canvas, opts) {
    opts = opts || {};
    const c = canvas.getContext("2d");
    const S = window.SCENE;
    const t = toDate(opts.now);
    const phaseName = phaseAt(t.getHours());
    const night = phaseName === "night";

    const ms = t.getTime();
    const scene = opts.scene || { weather: "clear", temp: null, party: "", trip: false, note: "" };
    // opts.since: time since the scene began, in the demo mode. The walk then skips the empty window.
    const since = opts.since === undefined ? ms : opts.since + (scene.party === "visit" || scene.party === "picnic" ? 6500 : 0);
    const cold = scene.temp !== null && scene.temp <= 0;
    const wet = scene.weather === "rain" || scene.weather === "storm";
    const ph = landscape(c, phaseName, scene.weather, t);
    if (scene.party === "rainbow" && !night) {
      rainbow(c);
      hills(c, ph.hillBack, ph.hillFront);
      sill(c, ph.sill, ph.sillEdge);
    }
    weatherBehind(c, scene, night, ms, since);
    if (scene.party === "fireflies" && (night || phaseName === "evening")) fireflies(c, ms);

    c.textBaseline = "middle";
    // The phone widget puts its own running clock here.
    if (opts.clock !== false) {
      const time = t.getHours() + ":" + String(t.getMinutes()).padStart(2, "0");
      text(c, time, 120, 45, 62, ph.text);
    }
    const date = WEEKDAYS[t.getDay()] + " " + t.getDate() + " " + MONTHS[t.getMonth()];
    text(c, date, 120, 86, 20, ph.text);

    if (scene.temp !== null) text(c, scene.temp + "°", 24, 21, 16, ph.text);
    if (scene.note) text(c, scene.note, 120, 226, 16, S.message.card);

    const sprites = S.sprites;
    if (scene.party === "christmas") stand(c, Math.floor(ms / 700) % 2 ? sprites.treeB : sprites.treeA, 170, 4);
    if (scene.weather === "snow") {
      const all = sprites.snowman, built = scene.party === "snowman" ? [6, 10, 17][Math.min(2, Math.floor(since / 1500))] : 17;
      stand(c, all.slice(all.length - built), scene.party === "christmas" ? 4 : 190, 4);
    }
    S.things.slice(0, scene.things || 0).forEach(function (t) { spr(c, sprites[t.sprite], t.x, t.y, t.cell); });
    if (["birthday", "anniversary", "visit", "picnic"].includes(scene.party) && drawPair(c, scene, ms, since, cold, wet)) {
      // The cat is away.
    } else if (play(c, scene, ms, since, cold, night)) {
      // The cat has a show.
    } else if (night && scene.party !== "fireworks") {
      const rows = dressed("sleep", cold);
      if (wet) spr(c, sprites.umbrella, 34, 208 - rows.length * 5 - 28, 5);
      if (scene.trip) stand(c, sprites.suitcase, 108, 5);
      stand(c, rows, 34, 5);
      for (let i = 0; i < 3; i++) {  // like snoreAt in scene_logic.h
        const t = (ms + i * 1500) % 4500, sway = Math.floor(t / 120) % 12;
        spr(c, sprites.snore, 104 + Math.floor(t / 180) + (sway < 6 ? sway : 12 - sway), 160 - Math.floor(t / 90),
          t < 1100 ? 1 : t < 2700 ? 2 : 3);
      }
    } else {
      let pose, x, flip = false;
      const cycle = 30000;
      const pos = ms % cycle;
      if (pos >= 12000 && pos < 20000) {
        // Walk out and back so the cat returns to its place at x 30.
        const p = (pos - 12000) / 8000;
        flip = p >= 0.5;
        const step = p < 0.5 ? p * 2 : 2 - p * 2;
        x = 30 + Math.round(step * 24) * 5;
        pose = Math.floor(pos / 250) % 2 === 0 ? "walkA" : "walkB";
      } else {
        x = 30;
        pose = ms % 4000 < 200 ? "blink" : "sit";
        // A sad cat looks out of the window and now and then turns back to us.
        if (scene.mood === "sad") pose = (opts.since === undefined ? ms : since + 9500) % 12000 < 3500 ? "sad" : "back";
      }
      const rows = dressed(pose, cold);
      if (wet) spr(c, sprites.umbrella, x, 208 - rows.length * 5 - 28, 5, flip);
      if (scene.trip) stand(c, sprites.suitcase, x > 110 ? x - 48 : x + 74, 5);
      stand(c, rows, x, 5, flip);
    }

    weatherFront(c, scene, ms);
    if (opts.heart) {
      const small = ms % 1200 < 160 ? 1 : 0;  // it beats
      spr(c, sprites.heart, 204 + small * 3, 12 + small * 3, 4 - small);
    }
  }

  function drawLetter(canvas) {
    const c = canvas.getContext("2d");
    const S = window.SCENE;
    bands(c, S.message.sky, 240);
    hearts(c, Date.now());
    const rows = S.sprites.letter;
    spr(c, rows, (W - rows[0].length * 8) / 2, 208 - rows.length * 8, 8);
  }

  function wrap(c, str, maxWidth, fontStr) {
    c.font = fontStr;
    const lines = [];
    const paras = str.split("\n");
    for (let p = 0; p < paras.length; p++) {
      const para = paras[p];
      if (para === "") {
        lines.push("");
        continue;
      }
      const words = para.split(" ");
      let line = "";
      for (let w = 0; w < words.length; w++) {
        const word = words[w];
        const cand = line === "" ? word : line + " " + word;
        if (c.measureText(cand).width <= maxWidth) {
          line = cand;
          continue;
        }
        if (line !== "") {
          lines.push(line);
          line = "";
        }
        let rest = word;
        while (rest !== "" && c.measureText(rest).width > maxWidth) {
          let i = 1;
          while (i < rest.length && c.measureText(rest.slice(0, i + 1)).width <= maxWidth) i++;
          lines.push(rest.slice(0, i));
          rest = rest.slice(i);
        }
        line = rest;
      }
      lines.push(line);
    }
    return lines;
  }

  // Same layout as sillcat_card.cpp. Returns false when no room is left for the picture.
  // opts: now, scene. The background "now" is the sky of this moment.
  function drawText(canvas, value, artIndex, background, opts) {
    const c = canvas.getContext("2d");
    const S = window.SCENE;
    const m = S.message;
    const str = value == null ? "" : String(value);
    const artNo = artIndex > 0 && artIndex < S.art.length ? artIndex : 0;
    const pad = 14, maxArtCard = 152;

    let size = 24, lineHeight = 29;
    let lines = wrap(c, str, 188, font(size));
    if (lines.length > 5 || (artNo !== 0 && lines.length * lineHeight + pad * 2 > maxArtCard)) {
      size = 18;
      lineHeight = 22;
      lines = wrap(c, str, 188, font(size));
    }
    if (lines.length > 9) lines = lines.slice(0, 9);

    const height = lines.length * lineHeight + pad * 2;
    const showArt = height <= maxArtCard;
    const y = !showArt ? Math.round((240 - height) / 2) : height <= 100 ? 40 : 12;

    const now = toDate(opts && opts.now), ms = now.getTime();
    const scene = opts && opts.scene;
    const cold = !!scene && scene.temp !== null && scene.temp <= 0;
    let phase = null;
    if (background === "now") phase = landscape(c, phaseAt(now.getHours()), scene && scene.weather, now);
    else if (S.phases[background]) phase = landscape(c, background, "clear", now);
    else {
      bands(c, m.sky, 240);
      hearts(c, ms);
    }
    if (showArt) {
      const art = S.art[artNo];
      let name = art.sprite, cell = art.cell;
      if (name === "heart" && ms % 1200 < 160) cell--;
      if (name === "sit" && ms % 4000 < 200) name = "blink";
      if (name === "walkA" && Math.floor(ms / 250) % 2) name = "walkB";
      const rows = dressed(name, cold);
      const lift = Math.floor(rows.length * (art.cell - cell) / 2);
      spr(c, rows, Math.floor((W - rows[0].length * cell) / 2), 238 - lift - rows.length * cell, cell);
    }
    c.fillStyle = phase ? phase.sill : m.cardShadow;
    c.fillRect(20, y + 4, 208, height);
    c.fillStyle = m.card;
    c.fillRect(16, y, 208, height);

    c.font = font(size);
    c.textAlign = "center";
    c.textBaseline = "middle";
    c.fillStyle = m.text;
    lines.forEach(function (line, i) {
      c.fillText(line, 120, y + pad + lineHeight * i + lineHeight / 2);
    });

    return showArt;
  }

  function drawBackground(canvas, name) {
    const c = canvas.getContext("2d");
    const now = new Date();
    if (name === "now") {
      landscape(c, phaseAt(now.getHours()), "clear", now);
    } else if (window.SCENE.phases[name]) {
      landscape(c, name, "clear", now);
    } else {
      bands(c, window.SCENE.message.sky, 240);
      hearts(c, 0);
    }
  }

  function drawArt(canvas, index) {
    const c = canvas.getContext("2d");
    const art = window.SCENE.art[index];
    const rows = window.SCENE.sprites[art.sprite];
    c.clearRect(0, 0, canvas.width, canvas.height);
    spr(c, rows, (canvas.width - rows[0].length * art.cell) / 2, (canvas.height - rows.length * art.cell) / 2, art.cell);
  }

  function rgb(hex) {
    return [
      parseInt(hex.slice(1, 3), 16),
      parseInt(hex.slice(3, 5), 16),
      parseInt(hex.slice(5, 7), 16)
    ];
  }

  function drawDrawing(canvas, bytes) {
    const c = canvas.getContext("2d");
    const img = c.createImageData(240, 240);
    const d = img.data;
    const pal = window.SCENE.drawPalette.map(rgb);
    for (let i = 0; i < 57600; i++) {
      const b = bytes[i >> 1] || 0;
      const idx = (i & 1) ? (b & 15) : (b >> 4);
      const col = pal[idx];
      const o = i * 4;
      d[o] = col[0];
      d[o + 1] = col[1];
      d[o + 2] = col[2];
      d[o + 3] = 255;
    }
    c.putImageData(img, 0, 0);
  }

  // What the display shows now: the last shown message until its time runs out,
  // then the window, with a heart until the end of the day.
  // Messages up to the id cleared were sent away by the button.
  function current(messages, now, cleared) {
    let message = null, heart = false, last = -Infinity;
    messages.forEach(function (m) {
      if (m.id <= cleared) return;
      const shown = m.shown ? Date.parse(m.shown) : NaN;
      if (isNaN(shown)) return;
      if (new Date(shown).toDateString() === now.toDateString()) heart = true;
      if (shown > last) {
        message = m;
        last = shown;
      }
    });
    // An older message never returns, even if it was meant to stay longer.
    if (message && now.getTime() - last >= message.minutes * 60000) message = null;
    return { message: message, heart: heart };
  }

  window.SillcatWindow = {
    current: current,
    drawSpider: drawSpider,
    phaseAt: phaseAt,
    drawWindow: drawWindow,
    drawLetter: drawLetter,
    drawText: drawText,
    drawArt: drawArt,
    drawBackground: drawBackground,
    drawDrawing: drawDrawing
  };
})();
