/* Kiln Controller card for Home Assistant.
 *
 * An animated cross-section of the solar kiln with live readings from the
 * kiln controller's MQTT entities: spinning fans, airflow that moves while the
 * fans run, a hotbox that glows with its temperature, condensation drips when
 * they are likely, and tiles with temperature, humidity, water and dew point.
 * Self-contained, no libraries. Click anything to open its history.
 *
 * The sky shows Home Assistant's weather (sun or moon, clouds, rain, snow,
 * fog), and a light panel above the vent fans shows which of the conditions
 * that decide whether they run are met (green) or not (red).
 *
 *   type: custom:kiln-card
 *   prefix: kiln_controller          # optional: the entity id prefix
 *   weather: weather.forecast_home   # optional: the weather entity
 */
(() => {
const VERSION = '1.3.4';
let loadReported = false;

const entityIds = (p, weather) => {
  const s = n => `sensor.${p}_${n}`, b = n => `binary_sensor.${p}_${n}`, sel = n => `select.${p}_${n}`;
  const num = n => `number.${p}_${n}`;
  return {
    weather, batCrit: b('battery_critical'),
    gapOn: num('water_gap_to_start'), gapOff: num('water_gap_to_stop'),
    hotOn: num('hotbox_lead_to_start'), hotOff: num('hotbox_lead_to_stop'), hotOffBat: num('hotbox_lead_to_stop_on_battery'),
    strong: num('strong_heat_lead'),
    outT: s('outside_temperature'), outH: s('outside_humidity'), outW: s('outside_water_content'),
    hotT: s('hotbox_temperature'), hotH: s('hotbox_humidity'), hotW: s('hotbox_water_content'),
    kilnT: s('kiln_temperature'), kilnH: s('kiln_humidity'), kilnW: s('kiln_water_content'),
    dew: s('kiln_dew_point'), margin: s('coldest_surface_above_dew_point'),
    gap: s('water_gap'), heat: s('heat_difference'), reason: s('fan_decision'),
    bat: s('battery_voltage'), batA: s('battery_current'), batSoc: s('battery_charge'), boxT: s('electronics_box_temperature'), boxH: s('electronics_box_humidity'),
    fanL: b('vent_fans_left'), fanR: b('vent_fans_right'), mix: b('mixing_fans'),
    auto: `switch.${p}_automatic_fan_control`, batLow: b('battery_low'),
    modeL: sel('vent_fans_left_mode'), modeR: sel('vent_fans_right_mode'), modeMix: sel('mixing_fans_mode'),
    risk: b('condensation_likely'), burst: b('condensation_vent_burst'), sun: 'sun.sun',
  };
};

// Same Magnus constants as the controller.
const dewPoint = (t, rh) => {
  const g = Math.log(Math.max(rh, 0.1) / 100) + 17.62 * t / (243.12 + t);
  return 243.12 * g / (17.62 - g);
};

// Sensor colours match the controller's own web page.
const COLOURS = { out: '#2a78d6', kiln: '#eb6834', hot: '#1baf7a' };

// Hotbox fill: slate when cold, amber when warm, red near the 60 C limit.
const heatColour = t => {
  const stops = [[0, [122, 146, 166]], [20, [214, 170, 86]], [40, [240, 128, 48]], [60, [214, 52, 38]]];
  if (t <= stops[0][0]) return `rgb(${stops[0][1]})`;
  for (let i = 1; i < stops.length; i++) {
    const [t1, c1] = stops[i], [t0, c0] = stops[i - 1];
    if (t <= t1) {
      const f = (t - t0) / (t1 - t0);
      return `rgb(${c0.map((v, k) => Math.round(v + (c1[k] - v) * f))})`;
    }
  }
  return `rgb(${stops[stops.length - 1][1]})`;
};

const DROP = 'M12 2C12 2 3.5 12.5 3.5 20a8.5 8.5 0 0 0 17 0C20.5 12.5 12 2 12 2Z';

const fan = (id, entity, x, y, r) => `
  <g class="fan" id="${id}" data-e="${entity}" transform="translate(${x} ${y})">
    <circle class="fan-ring" r="${r}"/>
    <g class="blades">
      ${[0, 90, 180, 270].map(a => `<path transform="rotate(${a}) scale(${r / 16})" d="M0 -2.5C3 -15 13 -13 13.5 -4C10 -2 4 -1.5 0 -2.5Z"/>`).join('')}
      <circle class="hub" r="${r * 0.22}"/>
    </g>
  </g>`;

const badge = (id, entity, label, x, y, colour) => `
  <g class="badge" data-e="${entity}" transform="translate(${x} ${y})">
    <rect width="128" height="46" rx="12"/>
    <circle cx="14" cy="15" r="4" fill="${colour}"/>
    <text class="b-label" x="23" y="19">${label}</text>
    <text class="b-value" id="${id}T" x="12" y="38">–</text>
    <text class="b-rh" id="${id}H" x="116" y="38" text-anchor="end"></text>
  </g>`;

// Firewood stack: staggered rows of log ends on a pallet.
const logs = () => {
  let out = '';
  const tones = ['#a8703f', '#bf8650', '#94603a', '#b37a48'];
  for (let row = 0; row < 6; row++) {
    const y = 386 - row * 20, shift = row % 2 ? 11 : 0;
    for (let i = 0; i < 14; i++) {
      const x = 226 + shift + i * 23;
      if (x > 556) continue;
      const tone = tones[(row * 3 + i * 7) % tones.length];
      out += `<circle cx="${x}" cy="${y}" r="10.5" fill="${tone}"/><circle cx="${x}" cy="${y}" r="5.5" class="ring"/>`;
    }
  }
  return out;
};

// Weather drawn around the sun/moon position (70, 62). A cloud is three
// circles on a rounded base, all in one colour so they read as one shape.
const CLOUD = `<circle cx="-14" cy="2" r="13"/><circle cx="4" cy="-7" r="17"/><circle cx="20" cy="3" r="11"/><rect x="-27" y="2" width="58" height="14" rx="7"/>`;
const weatherArt = () => `
  <g id="wxCloud" class="wx-cloud" transform="translate(70 62)">${CLOUD}</g>
  <g id="wxRain" class="wx-rain" transform="translate(70 62)">${[-16, -4, 8, 20].map((x, i) =>
    `<line x1="${x}" y1="22" x2="${x - 4}" y2="34" style="animation-delay:${i * 0.2}s"/>`).join('')}</g>
  <g id="wxSnow" class="wx-snow" transform="translate(70 62)">${[-16, -2, 12, 24].map((x, i) =>
    `<circle cx="${x}" cy="${26 + (i % 2) * 6}" r="2.6" style="animation-delay:${i * 0.4}s"/>`).join('')}</g>
  <path id="wxBolt" class="wx-bolt" transform="translate(70 62)" d="M2 14L-8 32H0L-4 46L10 26H2L6 14Z"/>
  <g id="wxFog" class="wx-fog" transform="translate(70 62)"><line x1="-28" y1="24" x2="30" y2="24"/><line x1="-22" y1="31" x2="24" y2="31"/></g>
  <g id="wxWind" class="wx-wind" transform="translate(70 62)"><path d="M-30 -6H14a7 7 0 1 0 -7 -7"/><path d="M-30 4H22a7 7 0 1 1 -7 7"/></g>
  <text id="wxText" class="wx-text" x="70" y="108" text-anchor="middle"></text>`;

// Light panel above the vent fans: one row per condition.
const LEDS = [['ledAuto', 'Automatic'], ['ledBat', 'Battery OK'], ['ledGap', 'Wetter inside'],
  ['ledHeat', 'Hotbox heat'], ['ledStrong', 'Strong heat'], ['ledDew', 'Condensation']];
const ledPanel = () => `
  <g id="leds" transform="translate(6 114)">
    <rect class="led-panel" width="176" height="${LEDS.length * 13.5 + 6}" rx="5"/>
    ${LEDS.map(([id, label], i) => `
    <g class="led-row" id="${id}" transform="translate(0 ${10 + i * 13.5})">
      <rect class="led-hit" x="2" y="-6.5" width="172" height="13"/>
      <circle class="led" cx="11" cy="0" r="4"/>
      <text class="led-label" x="21" y="3.8">${label}</text>
      <text class="led-value" x="169" y="3.8" text-anchor="end"></text>
    </g>`).join('')}
  </g>`;

const tile = (key, entity, name, colour) => `
  <div class="tile" data-e="${entity}" style="--c:${colour}">
    <div class="t-name"><i></i>${name}</div>
    <div class="t-main">
      <span class="t-big" id="${key}Tv">–</span>
      <span class="t-rh">
        <svg class="drop" viewBox="0 0 24 32" aria-hidden="true">
          <defs><clipPath id="${key}Clip"><rect id="${key}Fill" x="0" y="32" width="24" height="32"/></clipPath></defs>
          <path class="drop-bg" d="${DROP}"/><path class="drop-fill" d="${DROP}" clip-path="url(#${key}Clip)"/>
        </svg>
        <span id="${key}Hv">–</span>
      </span>
    </div>
    <div class="t-sub" id="${key}Sub">&nbsp;</div>
  </div>`;

const STYLE = `
:host{--kc-text:var(--primary-text-color,#2a2622);--kc-dim:var(--secondary-text-color,#7a7168);--kc-line:var(--divider-color,rgba(0,0,0,.12));
  --kc-panel:var(--secondary-background-color,rgba(127,127,127,.08));--kc-ok:var(--success-color,#3c7a44);--kc-warn:var(--warning-color,#d08a12);
  --kc-bad:var(--error-color,#c4392f);--kc-info:var(--info-color,#2a78d6)}
ha-card{display:block;overflow:hidden}
.wrap{padding:16px;container-type:inline-size;color:var(--kc-text)}
.head{display:flex;align-items:center;justify-content:space-between;gap:10px;flex-wrap:wrap}
.title{display:flex;align-items:center;gap:10px;font-size:20px;font-weight:600}
.title svg{width:28px;height:28px}
.chips{display:flex;gap:6px;flex-wrap:wrap}
.chip{display:inline-flex;align-items:center;gap:6px;padding:4px 10px;border-radius:999px;font-size:12.5px;background:var(--kc-panel);color:var(--kc-dim);cursor:pointer;border:1px solid transparent}
.chip.on{color:var(--kc-ok);border-color:color-mix(in srgb,var(--kc-ok) 40%,transparent)}
.chip.warn{color:var(--kc-warn);border-color:color-mix(in srgb,var(--kc-warn) 45%,transparent)}
.chip.bad{color:var(--kc-bad);border-color:color-mix(in srgb,var(--kc-bad) 45%,transparent)}
.chip svg{width:14px;height:14px}
.chip.on svg.spin{animation:spin 1s linear infinite}
.status{display:flex;align-items:baseline;gap:10px;margin:12px 0 4px;padding:10px 14px;border-radius:12px;background:var(--kc-panel);cursor:pointer}
.status .dot{width:10px;height:10px;border-radius:50%;background:var(--kc-dim);flex:none;align-self:center}
.status.ok .dot{background:var(--kc-ok);box-shadow:0 0 0 0 var(--kc-ok);animation:pulse 2s infinite}
.status.info .dot{background:var(--kc-info);animation:pulse 2s infinite}
.status.bad .dot{background:var(--kc-bad)}
.status b{white-space:nowrap}
.status span.why{color:var(--kc-dim);font-size:14px}
.scene{display:block;width:100%;height:auto;margin-top:6px;user-select:none}
.scene text{font-family:inherit}
.ground{fill:color-mix(in srgb,var(--kc-dim) 14%,transparent)}
.interior{fill:url(#interior)}
.wall{stroke:var(--kc-dim);stroke-width:5;stroke-linecap:round;fill:none}
.glass{stroke:#9fd3f0;stroke-width:3;stroke-linecap:round;opacity:.9}
.bitumen{stroke:#2b2522;stroke-width:6;stroke-linecap:round}
.hotbox{transition:fill 2s;opacity:.85}
.pallet{fill:#6e4c30}
.ring{fill:none;stroke:rgba(60,35,15,.35);stroke-width:1.3}
.duct{fill:color-mix(in srgb,var(--kc-dim) 22%,transparent);stroke:var(--kc-dim);stroke-width:1.5}
.vent line{stroke:var(--kc-dim);stroke-width:2}
.fanbox{fill:color-mix(in srgb,var(--kc-dim) 18%,transparent);stroke:var(--kc-dim);stroke-width:1.5}
.fan{cursor:pointer}
.fan-ring{fill:var(--card-background-color,#fff);stroke:var(--kc-dim);stroke-width:2}
.fan .blades{fill:var(--kc-dim);transform-box:fill-box;transform-origin:center}
.fan .hub{fill:var(--kc-text)}
.fan.on .fan-ring{stroke:var(--kc-ok)}
.fan.on .blades{fill:var(--kc-ok);animation:spin .7s linear infinite}
.mount{stroke:var(--kc-dim);stroke-width:2}
.track{fill:none;stroke-width:3;opacity:.12;stroke-linecap:round}
.flow{fill:none;stroke-width:5;stroke-linecap:round;stroke-dasharray:0 18;opacity:0;transition:opacity .6s}
.venting .flow{opacity:.95;animation:flow .9s linear infinite}
.f-cool{stroke:#5aa2e6}.f-warm{stroke:#f08a3c}.f-wet{stroke:#7fb0c8}
.venting .f-cool{animation-duration:1.1s}
.swirl{fill:none;stroke:var(--kc-ok);stroke-width:2.5;stroke-dasharray:6 6;opacity:0}
.mixing .swirl{opacity:.8;animation:flow .8s linear infinite}
.drip{fill:#6cb6e8;opacity:0;transition:opacity 1s}
.condense .drip{opacity:.8}
.dripping .drip{animation:drip 2.6s ease-in infinite}
.sun .rays{stroke:#f2b331;stroke-width:3;stroke-linecap:round;transform-box:fill-box;transform-origin:center;animation:spin 24s linear infinite}
.sun circle{fill:#f6c23e}
.beam{stroke:#f6c23e;stroke-width:2;stroke-dasharray:3 9;opacity:.5;animation:flow 1.6s linear infinite}
.moon{fill:#c9d3e0}
.night .sun,.day .moon,.night .beam{display:none}
.no-celestial .sun,.no-celestial .moon,.no-beams .beam{display:none}
.wx-cloud{fill:#c3ccd6;stroke:rgba(0,0,0,.08)}
.wx-cloud.dark{fill:#8d98a5}
.wx-rain line{stroke:#5aa2e6;stroke-width:2.5;stroke-linecap:round;animation:rain 1s linear infinite}
.wx-snow circle{fill:#e8eef5;animation:snow 2s linear infinite}
.wx-bolt{fill:#f6c23e}
.wx-fog line,.wx-wind path{stroke:#aab4bf;stroke-width:3;stroke-linecap:round;fill:none}
.wx-text{font-size:11px;fill:var(--kc-dim)}
#sky{cursor:pointer}
.led-panel{fill:#16181b;stroke:color-mix(in srgb,var(--kc-dim) 55%,transparent);stroke-width:1}
.led-row{cursor:pointer}
.led-hit{fill:transparent}
.led{fill:#5a1f1b;stroke:rgba(0,0,0,.4);stroke-width:.6;transition:fill .4s}
.led-row.met .led{fill:#43e06b;filter:drop-shadow(0 0 2.5px #43e06b)}
.led-row.unmet .led{fill:#ef4b3c;filter:drop-shadow(0 0 2.5px #ef4b3c)}
.led-row.unknown .led{fill:#55595e}
.led-label{font-size:11px;fill:#d7dce1}
.led-value{font-size:10.5px;fill:#8f979f;font-variant-numeric:tabular-nums}
.badge{cursor:pointer}
.badge rect{fill:var(--card-background-color,#fff);stroke:var(--kc-line);filter:drop-shadow(0 1px 3px rgba(0,0,0,.18))}
.b-label{font-size:11px;fill:var(--kc-dim);letter-spacing:.04em;text-transform:uppercase}
.b-value{font-size:17px;font-weight:600;fill:var(--kc-text)}
.b-rh{font-size:12px;fill:var(--kc-dim)}
.leader{stroke:var(--kc-dim);stroke-width:1.2;stroke-dasharray:2 3}
.tiles{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:10px;margin-top:12px}
.tile{border-radius:12px;padding:10px 12px;background:var(--kc-panel);cursor:pointer;transition:transform .15s}
.tile:hover{transform:translateY(-1px)}
.t-name{display:flex;align-items:center;gap:7px;font-size:13px;color:var(--kc-dim)}
.t-name i{width:9px;height:9px;border-radius:50%;background:var(--c)}
.t-main{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-top:4px}
.t-big{font-size:24px;font-weight:600;white-space:nowrap}
.t-rh{display:inline-flex;align-items:center;gap:3px;font-size:14px;color:var(--kc-dim);white-space:nowrap}
.drop{width:16px;height:21px}
.drop-bg{fill:none;stroke:#4f9fdc;stroke-width:1.8}
.drop-fill{fill:#4f9fdc;opacity:.75}
.drop rect{transition:y 1s}
.t-sub{font-size:12.5px;color:var(--kc-dim);margin-top:2px}
.bat{display:flex;align-items:center;gap:8px;margin-top:6px}
.bat-body{position:relative;width:44px;height:20px;border:2px solid var(--kc-dim);border-radius:5px}
.bat-body:after{content:'';position:absolute;right:-6px;top:5px;width:3px;height:6px;border-radius:0 2px 2px 0;background:var(--kc-dim)}
.bat-fill{position:absolute;left:2px;top:2px;bottom:2px;border-radius:2px;background:var(--kc-ok);transition:width 1s}
.bat-fill.charging{background-image:linear-gradient(90deg,transparent,rgba(255,255,255,.55),transparent);background-size:30px 100%;background-repeat:no-repeat;animation:shine 1.6s linear infinite}
.gap-arrow{font-size:22px;font-weight:600}
.dim{color:var(--kc-dim)}
@keyframes spin{to{transform:rotate(360deg)}}
@keyframes flow{to{stroke-dashoffset:-18}}
@keyframes drip{0%{opacity:0;transform:translateY(0)}15%{opacity:1}80%{opacity:1}100%{opacity:0;transform:translateY(26px)}}
@keyframes pulse{0%{box-shadow:0 0 0 0 color-mix(in srgb,currentColor 0%,transparent)}50%{box-shadow:0 0 0 5px rgba(60,122,68,.18)}100%{box-shadow:0 0 0 0 rgba(60,122,68,0)}}
@keyframes rain{0%{opacity:0;transform:translateY(-4px)}30%{opacity:1}100%{opacity:0;transform:translateY(8px)}}
@keyframes snow{0%{opacity:0;transform:translateY(-3px)}30%{opacity:1}100%{opacity:0;transform:translateY(7px)}}
@keyframes shine{from{background-position:-30px 0}to{background-position:44px 0}}
@container (max-width:560px){.badge,.leader{display:none}.title{font-size:17px}}
@media (prefers-reduced-motion:reduce){*{animation:none!important}}
`;

const SCENE = `
<svg class="scene" id="scene" viewBox="0 18 800 402" role="img" aria-label="Kiln cross-section">
  <defs>
    <linearGradient id="interior" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#eb6834" stop-opacity=".16"/><stop offset="1" stop-color="#eb6834" stop-opacity=".03"/>
    </linearGradient>
    ${[['aCool', '#5aa2e6'], ['aWarm', '#f08a3c'], ['aWet', '#7fb0c8']].map(([id, c]) =>
      `<marker id="${id}" viewBox="0 0 10 10" refX="6" refY="5" markerWidth="4.5" markerHeight="4.5" orient="auto"><path d="M0 0L10 5L0 10Z" fill="${c}"/></marker>`).join('')}
  </defs>
  <rect class="ground" x="0" y="408" width="800" height="12" rx="3"/>

  <g id="sky" data-e="WX">
    <g class="sun" transform="translate(70 62)">
      <g class="rays">${Array.from({ length: 8 }, (_, i) => `<line x1="0" y1="-30" x2="0" y2="-38" transform="rotate(${i * 45})"/>`).join('')}</g>
      <circle r="22"/>
    </g>
    <line class="beam" x1="96" y1="84" x2="210" y2="196"/><line class="beam" x1="100" y1="70" x2="360" y2="152"/><line class="beam" x1="104" y1="60" x2="520" y2="108"/>
    <path class="moon" d="M82 40a24 24 0 1 0 14 40a19 19 0 1 1 -14 -40Z"/>
    ${weatherArt()}
  </g>
  ${ledPanel()}

  <polygon class="interior" points="130,250 640,110 640,408 130,408"/>
  <polygon class="hotbox" id="hotbox" data-e="HOT" points="118,230 652,84 640,110 130,250" fill="#7a92a6"/>
  <line class="glass" x1="114" y1="231" x2="656" y2="83"/>
  <line class="bitumen" x1="130" y1="250" x2="640" y2="110"/>
  <path class="wall" d="M130 252V408H640V110"/>

  <rect class="pallet" x="208" y="398" width="362" height="9" rx="2"/>
  <g>${logs()}</g>

  <rect class="duct" x="606" y="140" width="26" height="250" rx="3"/>
  <g class="vent"><line x1="640" y1="128" x2="660" y2="128"/><line x1="640" y1="146" x2="660" y2="146"/></g>

  <polygon class="fanbox" points="40,206 100,206 126,231 128,249 100,288 40,288"/>
  ${fan('fanL', 'FANL', 70, 228, 17)}
  ${fan('fanR', 'FANR', 70, 266, 17)}
  <text x="70" y="306" text-anchor="middle" class="b-label">vent fans</text>

  <line class="mount" x1="470" y1="162" x2="470" y2="150"/>
  ${fan('mix', 'MIX', 470, 180, 15)}
  <g id="mixing"><path class="swirl" d="M440 214a34 34 0 1 1 60 0"/></g>

  <g id="flows">
    <path class="track f-cool" d="M4 247H34"/><path class="flow f-cool" d="M4 247H34" marker-end="url(#aCool)"/>
    <path class="track f-warm" d="M138 236L622 104"/><path class="flow f-warm" d="M138 236L622 104" marker-end="url(#aWarm)"/>
    <path class="track f-warm" d="M630 120C580 150 520 168 440 236S420 382 560 388H596"/>
    <path class="flow f-warm" d="M630 120C580 150 520 168 440 236S420 382 560 388H596" marker-end="url(#aWarm)"/>
    <path class="track f-wet" d="M619 384V156Q619 137 640 137H722"/><path class="flow f-wet" d="M619 384V156Q619 137 640 137H722" marker-end="url(#aWet)"/>
  </g>

  <g id="drips">${[250, 330, 410, 500, 570].map((x, i) => {
    const y = 250 - 0.2745 * (x - 130) + 7;
    return `<g transform="translate(${x - 5} ${y})"><path class="drip" style="animation-delay:${i * 0.5}s" d="M5 0C5 0 0 6 0 9a5 5 0 0 0 10 0C10 6 5 0 5 0Z"/></g>`;
  }).join('')}</g>

  <line class="leader" x1="306" y1="166" x2="330" y2="185"/>
  ${badge('bHot', 'HOT', 'Hotbox', 252, 120, COLOURS.hot)}
  ${badge('bKiln', 'KILN', 'Kiln', 262, 222, COLOURS.kiln)}
  ${badge('bOut', 'OUT', 'Outside', 12, 324, COLOURS.out)}
  <text x="690" y="124" class="b-label">outlet</text>
</svg>`;

class KilnCard extends HTMLElement {
  constructor() {
    super();
    // On a slow load Home Assistant can set hass before this element is
    // upgraded, leaving a plain property that hides the setter. Replay it.
    if (Object.prototype.hasOwnProperty.call(this, 'hass')) {
      const h = this.hass;
      delete this.hass;
      this.hass = h;
    }
  }

  setConfig(config) {
    try {
      this._config = { prefix: 'kiln_controller', weather: 'weather.forecast_home', ...config };
      this._e = entityIds(this._config.prefix, this._config.weather);
      if (!this.shadowRoot) this._build();
    } catch (err) {
      this._fail('setConfig', err);
    }
  }

  set hass(hass) {
    this._hass = hass;
    // Temporary diagnostic: one line per browser in the Home Assistant log, to
    // see which devices load the card.
    if (!loadReported) {
      loadReported = true;
      this._log('warning', `kiln-card ${VERSION} loaded ${Math.round(performance.now())} ms after page start on ${navigator.userAgent}`);
    }
    if (this._pending) { this._log('error', this._pending); this._pending = null; }
    if (!this.shadowRoot || this._failed) return;
    try {
      this._update();
    } catch (err) {
      this._fail('update', err);
    }
  }

  _log(level, message) {
    if (!this._hass) return;
    this._hass.callService('system_log', 'write', { message, level, logger: 'kiln_card' }).catch(() => {});
  }

  // Shows the error in the card and sends it to the Home Assistant log, with
  // the browser, instead of Home Assistant's bare "Configuration error".
  _fail(where, err) {
    this._failed = true;
    const msg = `kiln-card ${VERSION} ${where} failed on ${navigator.userAgent}: ${(err && err.stack) || err}`;
    console.error(msg);
    if (this._hass) this._log('error', msg); else this._pending = msg;
    const root = this.shadowRoot || this.attachShadow({ mode: 'open' });
    root.innerHTML = '<ha-card style="padding:16px"><b>Kiln card error</b><pre style="white-space:pre-wrap;font-size:12px"></pre></ha-card>';
    root.querySelector('pre').textContent = msg;
  }

  getCardSize() { return 10; }
  getGridOptions() { return { columns: 'full', min_columns: 6, rows: 'auto' }; }
  static getStubConfig() { return {}; }

  _build() {
    const e = this._e;
    const root = this.attachShadow({ mode: 'open' });
    // Clicking a fan opens its Auto / On / Off selector.
    const placeholders = { HOT: e.hotT, KILN: e.kilnT, OUT: e.outT, FANL: e.modeL, FANR: e.modeR, MIX: e.modeMix, WX: e.weather };
    let scene = SCENE.replace(/data-e="(HOT|KILN|OUT|FANL|FANR|MIX|WX)"/g, (_, k) => `data-e="${placeholders[k]}"`);
    // Each light opens the reading it is judged on.
    const ledEntity = { ledAuto: e.auto, ledBat: e.bat, ledGap: e.gap, ledHeat: e.heat, ledStrong: e.heat, ledDew: e.risk };
    scene = scene.replace(/class="led-row" id="(\w+)"/g, (m, id) => `${m} data-e="${ledEntity[id]}"`);
    root.innerHTML = `<style>${STYLE}</style>
<ha-card>
  <div class="wrap">
    <div class="head">
      <div class="title">
        <svg viewBox="0 0 24 24" aria-hidden="true"><path fill="#eb6834" d="M12 2c1 3-1 5-2.5 6.5S7 12 7 14a5 5 0 0 0 10 0c0-2-1-3.5-2-4.5.3 1.6-.4 2.8-1.5 3.2.6-3.2-.4-6.7-1.5-10.7Z"/></svg>
        Solar kiln
      </div>
      <div class="chips">
        <span class="chip" id="cAuto" data-e="${e.auto}"></span>
        <span id="cForced" class="chips"></span>
        <span class="chip" id="cMix" data-e="${e.modeMix}"><svg class="spin" viewBox="0 0 24 24"><path fill="currentColor" d="M12 11a1 1 0 1 0 0 2 1 1 0 0 0 0-2m.5-9c4.5 0 4.6 3.6 2.2 4.8-1 .5-1.4 1.4-1.6 2.3.5.2.9.5 1.2.9 3.7-2 7.7-1.2 7.7 2.3 0 4.5-3.6 4.6-4.8 2.2-.5-1-1.5-1.4-2.3-1.6-.2.5-.5.9-.9 1.2 2 3.7 1.2 7.7-2.3 7.7-4.5 0-4.6-3.6-2.2-4.8 1-.5 1.4-1.4 1.6-2.3-.5-.2-.9-.5-1.2-.9-3.7 2-7.7 1.2-7.7-2.3 0-4.5 3.6-4.6 4.8-2.2.5 1 1.5 1.4 2.3 1.6.2-.5.5-.9.9-1.2-2-3.7-1.2-7.7 2.3-7.7"/></svg><span></span></span>
        <span class="chip" id="cDew" data-e="${e.risk}"></span>
      </div>
    </div>
    <div class="status" id="status" data-e="${e.reason}"><span class="dot"></span><b id="stTitle">–</b><span class="why" id="stWhy"></span></div>
    ${scene}
    <div class="tiles">
      ${tile('out', e.outT, 'Outside', COLOURS.out)}
      ${tile('hot', e.hotT, 'Hotbox', COLOURS.hot)}
      ${tile('kiln', e.kilnT, 'Kiln', COLOURS.kiln)}
      <div class="tile" data-e="${e.gap}" style="--c:#4f9fdc">
        <div class="t-name"><i></i>Moisture out</div>
        <div class="t-main"><span class="t-big" id="gapV">–</span><span class="gap-arrow" id="gapA"></span></div>
        <div class="t-sub" id="gapSub">&nbsp;</div>
      </div>
      <div class="tile" data-e="${e.bat}" style="--c:#7d5bd0">
        <div class="t-name"><i></i>Battery</div>
        <div class="t-main"><span class="t-big" id="batV">–</span></div>
        <div class="bat"><div class="bat-body"><div class="bat-fill" id="batFill" style="width:0"></div></div><span class="t-sub" id="batSub"></span></div>
      </div>
      <div class="tile" id="boxTile" data-e="${e.boxT}" style="--c:#8a8178">
        <div class="t-name"><i></i>Electronics box</div>
        <div class="t-main"><span class="t-big" id="boxV">–</span><span class="t-rh" id="boxH"></span></div>
        <div class="t-sub" id="boxSub">&nbsp;</div>
      </div>
    </div>
  </div>
</ha-card>`;
    root.addEventListener('click', ev => {
      const el = ev.composedPath().find(n => n.dataset && n.dataset.e);
      if (!el) return;
      const event = new Event('hass-more-info', { bubbles: true, composed: true });
      event.detail = { entityId: el.dataset.e };
      this.dispatchEvent(event);
    });
    if (this._hass) this._update();
  }

  _st(id) { return this._hass && this._hass.states[id]; }
  _num(id) {
    const s = this._st(id);
    const v = s ? parseFloat(s.state) : NaN;
    return Number.isFinite(v) ? v : null;
  }
  _on(id) { const s = this._st(id); return !!s && s.state === 'on'; }

  _update() {
    const $ = id => this.shadowRoot.getElementById(id), e = this._e, f1 = v => v.toFixed(1);
    const fanL = this._on(e.fanL), fanR = this._on(e.fanR), mix = this._on(e.mix);
    const auto = this._on(e.auto), batLow = this._on(e.batLow), risk = this._on(e.risk), burst = this._on(e.burst);
    const venting = fanL || fanR;

    // Scene state.
    const scene = $('scene');
    scene.classList.toggle('venting', venting);
    scene.classList.toggle('mixing', mix);
    // Inside the dew_margin buffer: droplets on the roof. Under 1 C to spare,
    // where water is really forming: dripping.
    const margin = this._num(e.margin);
    const forming = risk && margin != null && margin < 1;
    scene.classList.toggle('condense', risk);
    scene.classList.toggle('dripping', forming);
    const sun = this._st(e.sun);
    const day = !sun || sun.state === 'above_horizon';
    scene.classList.toggle('day', day);
    scene.classList.toggle('night', !day);
    this._weather(scene, day);
    this._leds(venting);
    $('fanL').classList.toggle('on', fanL);
    $('fanR').classList.toggle('on', fanR);
    $('mix').classList.toggle('on', mix);
    const hotT = this._num(e.hotT);
    if (hotT != null) $('hotbox').setAttribute('fill', heatColour(hotT));

    // Sensors: scene badges and tiles.
    for (const [key, t, h, w, badgeId] of [['out', e.outT, e.outH, e.outW, 'bOut'], ['hot', e.hotT, e.hotH, e.hotW, 'bHot'], ['kiln', e.kilnT, e.kilnH, e.kilnW, 'bKiln']]) {
      const T = this._num(t), H = this._num(h), W = this._num(w);
      $(badgeId + 'T').textContent = T == null ? '–' : f1(T) + ' °C';
      $(badgeId + 'H').textContent = H == null ? '' : Math.round(H) + ' %';
      $(key + 'Tv').textContent = T == null ? '–' : f1(T) + ' °C';
      $(key + 'Hv').textContent = H == null ? '–' : Math.round(H) + ' %';
      $(key + 'Fill').setAttribute('y', H == null ? 32 : 32 - 30 * Math.min(H, 100) / 100);
      const dew = key === 'kiln' ? this._num(e.dew) : (T != null && H != null ? dewPoint(T, H) : null);
      const parts = [];
      if (W != null) parts.push(f1(W) + ' g/m³');
      if (dew != null) parts.push('dew ' + f1(dew) + ' °C');
      $(key + 'Sub').textContent = T == null ? 'no reading' : parts.join(' · ') || ' ';
    }

    // Moisture balance.
    const gap = this._num(e.gap), heat = this._num(e.heat);
    $('gapV').textContent = gap == null ? '–' : (gap > 0 ? '+' : '') + f1(gap) + ' g/m³';
    $('gapA').textContent = gap == null ? '' : gap > 0 ? '↗' : '↘';
    $('gapA').style.color = gap == null ? '' : gap > 0 ? 'var(--kc-ok)' : 'var(--kc-dim)';
    $('gapSub').textContent = gap == null ? 'no reading' :
      (gap > 0 ? 'kiln air is wetter than incoming' : 'incoming air is wetter') +
      (heat == null ? '' : ` · hotbox ${heat >= 0 ? '+' : ''}${f1(heat)} °C`);

    // Battery: the controller's charge estimate when there is one, else
    // 11.5 V empty to 12.8 V full at rest. Charging from the current (+ into
    // the battery) when there is a reading, else 13.3 V and up.
    const v = this._num(e.bat), amps = this._num(e.batA), soc = this._num(e.batSoc);
    $('batV').textContent = v == null ? '–' : v.toFixed(2) + ' V';
    const fill = $('batFill');
    const pct = soc != null ? soc : v == null ? null : (v - 11.5) / 1.3 * 100;
    fill.style.width = pct == null ? '0' : Math.max(4, Math.min(100, pct)) * 0.38 + 'px';
    fill.style.backgroundColor = batLow || (v != null && v < 11.9) ? 'var(--kc-bad)' : v != null && v < 12.2 ? 'var(--kc-warn)' : 'var(--kc-ok)';
    const charging = amps != null ? amps > 0.05 : v != null && v >= 13.3;
    fill.classList.toggle('charging', charging);
    const ampsText = (amps == null ? '' : ` ${amps > 0 ? '+' : ''}${amps.toFixed(2)} A`) +
      (soc == null ? '' : ` · ~${Math.round(soc)} %`);
    $('batSub').textContent = v == null ? 'no reading' : (batLow ? 'low: fans held off' : charging ? 'charging' : 'on battery') + ampsText;
    $('batSub').style.color = batLow ? 'var(--kc-bad)' : '';

    // Electronics box: hidden until its sensor reports.
    const bT = this._num(e.boxT), bH = this._num(e.boxH);
    $('boxTile').style.display = bT == null ? 'none' : '';
    if (bT != null) {
      $('boxV').textContent = f1(bT) + ' °C';
      $('boxH').textContent = bH == null ? '' : Math.round(bH) + ' %';
      $('boxSub').textContent = bH == null ? ' ' : 'dew ' + f1(dewPoint(bT, bH)) + ' °C';
    }

    // Header chips.
    const chip = (id, text, cls) => { const c = $(id); const label = c.querySelector('span') || c; label.textContent = text; c.className = 'chip' + (cls ? ' ' + cls : ''); };
    chip('cAuto', auto ? 'Automatic' : 'Manual / log only', auto ? 'on' : 'warn');
    // A chip for each output forced on or off, which overrides fan control.
    const forced = [['Left fans', e.modeL], ['Right fans', e.modeR], ['Mixing fans', e.modeMix]]
      .map(([label, id]) => [label, id, this._st(id)]).filter(([, , st]) => st && (st.state === 'On' || st.state === 'Off'));
    const box = $('cForced');
    box.textContent = '';
    for (const [label, id, st] of forced) {
      const c = document.createElement('span');
      c.className = 'chip warn';
      c.dataset.e = id;
      c.textContent = `${label} forced ${st.state.toLowerCase()}`;
      box.appendChild(c);
    }
    chip('cMix', mix ? 'Mixing on' : 'Mixing off', mix ? 'on' : '');
    const spare = margin == null ? '' : ` (${f1(margin)} °C spare)`;
    chip('cDew', forming ? 'Condensation likely' + spare : risk ? 'Condensation risk' + spare : 'No condensation' + spare, risk ? 'warn' : '');

    // Status line.
    const reasonState = this._st(e.reason);
    const why = reasonState && !['unknown', 'unavailable'].includes(reasonState.state) ? reasonState.state : '';
    let title, cls;
    if (batLow) { title = 'Battery low'; cls = 'bad'; }
    else if (burst) { title = 'Condensation burst'; cls = 'info'; }
    else if (venting) { title = 'Venting'; cls = 'ok'; }
    else { title = 'Resting'; cls = ''; }
    $('status').className = 'status ' + cls;
    $('stTitle').textContent = title;
    $('stWhy').textContent = why ? why.charAt(0).toUpperCase() + why.slice(1) : '';
  }

  // The sky follows the weather entity: the sun or moon (from sun.sun) shows
  // when it is clear, partly cloudy or windy, with clouds, rain, snow,
  // lightning or fog drawn as the condition says. No weather entity: just the
  // sun or moon, as before.
  _weather(scene, day) {
    const $ = id => this.shadowRoot.getElementById(id);
    const w = this._st(this._e.weather);
    const c = w && !['unknown', 'unavailable'].includes(w.state) ? w.state : null;
    const has = (...names) => !!c && names.includes(c);
    const celestial = !c || has('sunny', 'clear-night', 'partlycloudy', 'windy', 'windy-variant', 'exceptional');
    const cloud = has('partlycloudy', 'cloudy', 'rainy', 'pouring', 'snowy', 'snowy-rainy', 'hail', 'lightning', 'lightning-rainy', 'fog', 'windy-variant');
    scene.classList.toggle('no-celestial', !celestial);
    scene.classList.toggle('no-beams', !has('sunny') && !!c);
    const cl = $('wxCloud');
    cl.style.display = cloud ? '' : 'none';
    // Partly cloudy: a smaller cloud in front of the sun or moon.
    cl.setAttribute('transform', has('partlycloudy', 'windy-variant') ? 'translate(86 76) scale(.72)' : 'translate(70 62)');
    cl.classList.toggle('dark', has('pouring', 'lightning', 'lightning-rainy', 'hail'));
    $('wxRain').style.display = has('rainy', 'pouring', 'snowy-rainy', 'lightning-rainy') ? '' : 'none';
    $('wxSnow').style.display = has('snowy', 'snowy-rainy', 'hail') ? '' : 'none';
    $('wxBolt').style.display = has('lightning', 'lightning-rainy') ? '' : 'none';
    $('wxFog').style.display = has('fog') ? '' : 'none';
    $('wxWind').style.display = has('windy', 'windy-variant') ? '' : 'none';
    const NAMES = { 'clear-night': 'Clear', partlycloudy: 'Partly cloudy', 'snowy-rainy': 'Sleet', 'lightning-rainy': 'Thunderstorm',
      lightning: 'Lightning', 'windy-variant': 'Windy', exceptional: 'Exceptional' };
    const name = c ? NAMES[c] || c.charAt(0).toUpperCase() + c.slice(1) : '';
    const t = w && w.attributes ? w.attributes.temperature : null;
    $('wxText').textContent = c ? name + (t != null ? ` · ${(+t).toFixed(1)} °C` : '') : '';
  }

  // Lights for the conditions behind the vent fan decision. Thresholds come
  // from the controller's own settings, the stop values while the fans run
  // (as the controller uses them), else the start values.
  _leds(venting) {
    const e = this._e, $ = id => this.shadowRoot.getElementById(id), f1 = v => v.toFixed(1);
    const set = (id, met, value) => {
      const row = $(id);
      row.classList.remove('met', 'unmet', 'unknown');
      row.classList.add(met == null ? 'unknown' : met ? 'met' : 'unmet');
      row.querySelector('.led-value').textContent = value;
    };
    const cmp = (v, thr, lead) => v == null || thr == null ? [null, v == null ? '–' : f1(v)]
      : [v >= thr, `${lead && v > 0 ? '+' : ''}${f1(v)} ${v >= thr ? '≥' : '<'} ${+thr.toFixed(1)}`];

    const autoSt = this._st(e.auto);
    set('ledAuto', autoSt ? autoSt.state === 'on' : null, autoSt ? autoSt.state : '–');
    const v = this._num(e.bat), low = this._on(e.batLow) || this._on(e.batCrit);
    set('ledBat', v == null && !this._st(e.batLow) ? null : !low, v == null ? (low ? 'low' : '') : v.toFixed(2) + ' V');

    const gap = this._num(e.gap), heat = this._num(e.heat);
    const gapThr = this._num(venting ? e.gapOff : e.gapOn);
    set('ledGap', ...cmp(gap, gapThr, true));
    // On the battery (under 13.0 V) a running fan stops at the higher of the
    // two stop leads, as in the controller.
    let heatThr = this._num(e.hotOn);
    if (venting) {
      const off = this._num(e.hotOff), offBat = this._num(e.hotOffBat);
      heatThr = v != null && v < 13 && offBat != null ? Math.max(off ?? offBat, offBat) : off;
    }
    set('ledHeat', ...cmp(heat, heatThr, true));
    const strong = this._num(e.strong);
    set('ledStrong', ...(strong ? cmp(heat, strong, true) : [null, 'off']));
    const riskSt = this._st(e.risk), margin = this._num(e.margin);
    set('ledDew', riskSt ? riskSt.state === 'on' : null, margin == null ? '' : `${f1(margin)} °C spare`);
  }
}

if (!customElements.get('kiln-card')) customElements.define('kiln-card', KilnCard);

// On a slow device Home Assistant can build the dashboard before this script
// has run. It then puts an error card in our place and should rebuild it once
// kiln-card is defined, but on phones that rebuild gets lost and the card
// stays at "Configuration error" until a reload. So look for such stand-ins
// for a while after loading and ask Home Assistant to rebuild them.
const deepFind = (root, test, out = [], depth = 0) => {
  if (depth > 40) return out;
  for (const el of root.querySelectorAll('*')) {
    if (test(el)) out.push(el);
    if (el.shadowRoot) deepFind(el.shadowRoot, test, out, depth + 1);
  }
  return out;
};
// Temporary diagnostic: lines go to the Home Assistant log as soon as the
// frontend is connected, so a quick reload does not lose them.
const queue = [];
const diag = message => {
  queue.push(`kiln-card ${VERSION} @${Math.round(performance.now())} ms: ${message}`);
  flush();
};
const flush = () => {
  const ha = document.querySelector('home-assistant');
  const hass = ha && ha.hass;
  if (!hass || !hass.connected) return void setTimeout(flush, 250);
  while (queue.length) hass.callService('system_log', 'write',
    { level: 'warning', logger: 'kiln_card', message: `${queue.shift()} on ${navigator.userAgent}` }).catch(() => {});
};
const mentionsKiln = c => !!c && JSON.stringify(c).includes('custom:kiln-card');
const heal = when => {
  // Only an error card that stands in for this card counts as stuck; a working
  // kiln-card sits deeper inside Home Assistant's wrappers and is left alone.
  const stuck = deepFind(document, el => el.localName === 'hui-error-card'
    && (mentionsKiln(el._config) || mentionsKiln(el.config) || mentionsKiln(el.origConfig)));
  for (const el of stuck) {
    diag(`rebuilding a stuck error card (shown: ${getComputedStyle(el).display !== 'none'}) at the ${when} ms check`);
    for (const ev of ['ll-upgrade', 'll-rebuild']) el.dispatchEvent(new Event(ev, { bubbles: true, composed: true }));
  }
};
const huiCards = () => deepFind(document, el => el.localName === 'hui-card').length;
diag(`script ran; ${huiCards()} dashboard cards built so far`);
[0, 500, 1000, 2000, 3000, 5000, 8000, 12000, 20000, 30000].forEach(t => setTimeout(() => heal(t), t));

window.customCards = window.customCards || [];
window.customCards.push({ type: 'kiln-card', name: 'Kiln card', description: 'Animated cross-section of the solar kiln' });
console.info(`%c KILN-CARD %c ${VERSION} `, 'background:#eb6834;color:#fff;border-radius:3px 0 0 3px', 'background:#444;color:#fff;border-radius:0 3px 3px 0');
})();
