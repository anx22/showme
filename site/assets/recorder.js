// Draws the illustrated situations on one shared time axis.
// Texts come from the page (JSON in #recorder-text), so each language owns its wording.
const N = 61;
const LANES = ["core", "gpu", "clock", "vram", "pcie", "drive"];

// Small repeatable irregularity, so that every visit shows the same curves.
const wobble = (i, seed) => Math.sin(i * 1.7 + seed) * .6 + Math.sin(i * 3.1 + seed * 2.3) * .4;
const steady = (level, amount, seed) => Array.from({ length: N }, (_, i) => level + wobble(i, seed) * amount);
const move = (from, to, start, length, amount, seed) => Array.from({ length: N }, (_, i) => {
  const t = Math.min(1, Math.max(0, (i - start) / length));
  return from + (to - from) * t * t * (3 - 2 * t) + wobble(i, seed) * amount;
});

// from: second at which the finding begins; cause is the lane to look at first, effect the lanes that follow.
const CASES = {
  vram: { from: 38, cause: "vram", effect: ["gpu", "pcie"], data: {
    core: steady(31, 4, 1), gpu: move(98, 58, 38, 5, 2, 2), clock: steady(94, 1, 3),
    vram: move(66, 98, 8, 29, .3, 4), pcie: move(5, 69, 37, 6, 2, 5), drive: steady(6, 3, 6) } },
  full: { data: {
    core: steady(38, 5, 7), gpu: steady(99, .3, 8), clock: steady(95, .8, 9),
    vram: steady(62, .3, 10), pcie: steady(6, 2, 11), drive: steady(4, 2, 12) } },
  core: { from: 24, cause: "core", effect: ["gpu"], data: {
    core: move(46, 99.4, 22, 4, .5, 13), gpu: move(91, 35, 24, 5, 3, 14), clock: steady(93, 1, 15),
    vram: steady(47, .3, 16), pcie: steady(8, 2, 17), drive: steady(5, 2, 18) } },
  heat: { from: 30, cause: "clock", effect: [], data: {
    core: steady(36, 4, 19), gpu: steady(99, .3, 20), clock: move(96, 71, 30, 18, 1, 21),
    vram: steady(58, .3, 22), pcie: steady(6, 2, 23), drive: steady(4, 2, 24) } },
  drive: { from: 20, cause: "drive", effect: ["gpu"], data: {
    core: steady(27, 5, 25), gpu: move(88, 24, 21, 5, 5, 26), clock: steady(90, 1.5, 27),
    vram: steady(51, .3, 28), pcie: move(14, 4, 21, 5, 1.5, 29), drive: move(22, 99.3, 19, 3, .6, 30) } }
};

// What a lane stands for decides its colour: computing, storing or moving data.
const ROLE = { core: "compute", gpu: "compute", clock: "compute", vram: "memory", pcie: "io", drive: "io" };

// Icons on a 24 unit grid. o: outline, d: details, g: dot fields [x, y, columns, rows], 2.2 apart.
const pins = (n, a, b, at) => Array.from({ length: n }, (_, i) => at((a + (b - a) * i / (n - 1)).toFixed(2))).join("");
const FINGERS = [2, 7.5, 13, 18.5];
const ICONS = {
  core: { o: "M5 4h14a1 1 0 0 1 1 1v14a1 1 0 0 1-1 1h-14a1 1 0 0 1-1-1v-14a1 1 0 0 1 1-1z",
    d: pins(6, 6.5, 17.5, v => `M${v} 4v-2M${v} 20v2M4 ${v}h-2M20 ${v}h2`), g: [[7.6, 7.6, 5, 5]] },
  gpu: { o: "M3 5.5h18.5a1 1 0 0 1 1 1v9.5a1 1 0 0 1-1 1h-18.5M.8 3.2h2.2v17.5",
    d: pins(7, 5.5, 14, v => `M${v} 17v2.2`) + "M17.2 7.3a4 4 0 1 0 .01 0M17.2 10.3a1 1 0 1 0 .01 0", g: [[5.2, 8, 4, 4]] },
  clock: { o: "M2 17.5h4.5v-11h5.5v11h5.5v-11h4.5", d: "", g: [] },
  vram: { o: "M7.5 1.5h9a1 1 0 0 1 1 1v19a1 1 0 0 1-1 1h-9a1 1 0 0 1-1-1v-19a1 1 0 0 1 1-1z",
    d: pins(7, 4.2, 19.8, v => `M6.5 ${v}h-2.2M17.5 ${v}h2.2`), g: [[9.8, 4.3, 3, 8]] },
  pcie: { o: FINGERS.map(x => `M${x + .6} 6.5h2.3a.6 .6 0 0 1 .6 .6v14a.6 .6 0 0 1-.6 .6h-2.3a.6 .6 0 0 1-.6-.6v-14a.6 .6 0 0 1 .6-.6z`).join(""),
    d: "M1 3h22M1 2v2M23 2v2", g: FINGERS.map(x => [x + 1.75, 8.7, 1, 6]) },
  drive: { o: "M4 5.2v13.8c0 1.7 3.6 2.8 8 2.8s8-1.1 8-2.8v-13.8M4 5.2c0-1.7 3.6-2.8 8-2.8s8 1.1 8 2.8s-3.6 2.8-8 2.8s-8-1.1-8-2.8z",
    d: "M9.5 5.2c0-.5 1.1-.9 2.5-.9s2.5 .4 2.5 .9s-1.1 .9-2.5 .9s-2.5-.4-2.5-.9z", g: [[7.6, 11, 5, 4]] }
};

const root = document.querySelector(".recorder");
const text = JSON.parse(document.getElementById("recorder-text").textContent);
const plot = root.querySelector(".plot");
const canvas = plot.querySelector("canvas");
const pen = canvas.getContext("2d");
const cursor = root.querySelector(".cursor");
const time = root.querySelector("input[type=range]");
const now = root.querySelector(".axis output");
const say = root.querySelector(".say");
const why = root.querySelector(".why p");
const names = LANES.map(l => root.querySelector(`.lane-name[data-lane=${l}]`));
const values = LANES.map(l => root.querySelector(`.lane-value[data-lane=${l}]`));
const clamp = v => Math.min(100, Math.max(0, v));
const still = matchMedia("(prefers-reduced-motion: reduce)");
const NS = "http://www.w3.org/2000/svg";

const chambers = LANES.map((lane, k) => {
  const { o, d, g } = ICONS[lane];
  const svg = document.createElementNS(NS, "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("aria-hidden", "true");
  const add = (tag, attrs) => {
    const el = document.createElementNS(NS, tag);
    for (const a in attrs) el.setAttribute(a, attrs[a]);
    svg.append(el);
    return el;
  };
  const stroke = { fill: "none", "stroke-linejoin": "round", "stroke-linecap": "round" };
  add("path", { ...stroke, d, stroke: "var(--ink-2)", "stroke-width": .55 });
  add("path", { ...stroke, d: o, stroke: "var(--ink)", "stroke-width": .75 });
  const spots = [];
  g.forEach(([x, y, cols, rows]) => {
    for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) spots.push([x + c * 2.2, y + (rows - 1 - r) * 2.2, r]);
  });
  spots.sort((a, b) => a[2] - b[2] || a[0] - b[0]);
  names[k].prepend(svg);
  return spots.map(([cx, cy]) => add("circle", { cx, cy }));
});

function fillIcon(k, value) {
  const dots = chambers[k];
  const on = value > 0 ? Math.max(1, Math.round(value / 100 * dots.length)) : 0;
  const colour = LANES[k] === active.cause ? "finding-fill" : ROLE[LANES[k]];
  dots.forEach((dot, i) => {
    dot.setAttribute("r", i < on ? .78 : .5);
    dot.setAttribute("fill", `var(--${i < on ? colour : "ghost-dot"})`);
  });
}

let shown = LANES.map(l => CASES.vram.data[l].map(clamp));
let active = CASES.vram;
let frame = 0;

const at = (row, x) => {
  const p = x * (N - 1), i = Math.min(N - 2, Math.floor(p));
  return row[i] + (row[i + 1] - row[i]) * (p - i);
};

function draw(rows) {
  const w = plot.clientWidth, h = plot.clientHeight, scale = devicePixelRatio || 1;
  if (canvas.width !== Math.round(w * scale) || canvas.height !== Math.round(h * scale)) {
    canvas.width = Math.round(w * scale);
    canvas.height = Math.round(h * scale);
  }
  const css = getComputedStyle(root), colour = n => css.getPropertyValue(`--${n}`).trim();
  pen.setTransform(scale, 0, 0, scale, 0, 0);
  pen.clearRect(0, 0, w, h);

  const lane = h / LANES.length, count = 7, step = (lane - 8) / count;
  const cols = Math.floor(w / step), gap = w / cols;
  const start = active.cause ? active.from / (N - 1) : 2;
  const dot = (x, y, r) => { pen.moveTo(x + r, y); pen.arc(x, y, r, 0, 7); };

  rows.forEach((row, k) => {
    const id = LANES[k], base = (k + 1) * lane - 4 - step / 2;
    const plain = colour(ROLE[id]), marked = id === active.cause ? colour("finding-fill") : plain;
    pen.fillStyle = colour("hair");
    pen.fillRect(0, Math.round(k * lane), w, 1);

    const groups = { ghost: [], plain: [], marked: [] };
    for (let c = 0; c < cols; c++) {
      const t = c / (cols - 1), level = at(row, t) / 100 * count;
      for (let r = 0; r < count; r++) {
        const part = Math.min(1, level - r);
        const lit = ROLE[id] !== "memory" && (part >= .12 || (r === 0 && level > .035));
        groups[lit ? (t >= start ? "marked" : "plain") : "ghost"]
          .push([(c + .5) * gap, base - r * step, lit ? step * .375 * (.55 + .45 * Math.max(0, part)) : step * .13]);
      }
    }
    for (const [kind, c] of [["ghost", colour("ghost-dot")], ["plain", plain], ["marked", marked]]) {
      pen.fillStyle = c;
      pen.beginPath();
      groups[kind].forEach(p => dot(...p));
      pen.fill();
    }

    // Stored amounts change slowly and read better as a line.
    if (ROLE[id] === "memory") {
      const y = t => base + step / 2 - at(row, t) / 100 * count * step;
      const trace = (from, to, c) => {
        if (to <= from) return;
        pen.strokeStyle = c; pen.lineWidth = 2.5; pen.lineJoin = "round"; pen.beginPath();
        for (let t = from; t < to; t += .004) pen.lineTo(t * (w - 5), y(t));
        pen.lineTo(to * (w - 5), y(to)); pen.stroke();
      };
      trace(0, Math.min(1, start), plain);
      trace(start, 1, marked);
      pen.fillStyle = marked; pen.beginPath(); dot(w - 5, y(1), 4.5); pen.fill();
    }
  });

  if (active.cause) {
    const involved = [active.cause, ...active.effect].map(l => LANES.indexOf(l));
    pen.strokeStyle = colour("finding-fill");
    pen.lineWidth = 2;
    pen.setLineDash([3, 4]);
    pen.beginPath();
    pen.moveTo(start * w, Math.min(...involved) * lane + 2);
    pen.lineTo(start * w, (Math.max(...involved) + 1) * lane);
    pen.stroke();
    pen.setLineDash([]);
  }
}

function readings() {
  const i = Number(time.value);
  const ago = N - 1 - i;
  LANES.forEach((l, k) => { 
    const value = clamp(active.data[l][i]);
    values[k].textContent = Math.round(value);
    fillIcon(k, value);
  });
  cursor.style.left = `${i / (N - 1) * 100}%`;
  cursor.hidden = ago === 0;
  now.textContent = ago ? text.ago.replace("{s}", ago) : text.now;
  time.setAttribute("aria-valuetext", now.textContent + ": " +
    LANES.map((l, k) => `${text.lanes[l]} ${values[k].textContent} %`).join(", "));
}

function show(id) {
  active = CASES[id];
  LANES.forEach((l, k) => {
    names[k].classList.toggle("cause", l === active.cause);
    names[k].querySelector("span").dataset.mark = l === active.cause ? text.cases[id].mark : "";
    values[k].classList.toggle("cause", l === active.cause);
  });
  say.textContent = text.cases[id].say;
  why.textContent = text.cases[id].why;
  time.value = N - 1;
  readings();

  const from = shown, to = LANES.map(l => active.data[l].map(clamp)), start = performance.now();
  cancelAnimationFrame(frame);
  const step = t => {
    const p = still.matches ? 1 : Math.min(1, Math.max(0, (t - start) / 320));
    const e = 1 - (1 - p) ** 3;
    shown = to.map((row, l) => row.map((v, i) => from[l][i] + (v - from[l][i]) * e));
    draw(shown);
    if (p < 1) frame = requestAnimationFrame(step);
  };
  step(start);
}

root.querySelectorAll("input[name=case]").forEach(r => r.addEventListener("change", () => show(r.value)));
time.addEventListener("input", readings);
plot.addEventListener("pointermove", e => {
  if (e.pointerType !== "mouse") return;
  const box = e.currentTarget.getBoundingClientRect();
  time.value = Math.round((e.clientX - box.left) / box.width * (N - 1));
  readings();
});
plot.addEventListener("pointerleave", () => { time.value = N - 1; readings(); });

show(root.querySelector("input[name=case]:checked").value);
new ResizeObserver(() => draw(shown)).observe(plot);
matchMedia("(prefers-color-scheme: dark)").addEventListener("change", () => draw(shown));
