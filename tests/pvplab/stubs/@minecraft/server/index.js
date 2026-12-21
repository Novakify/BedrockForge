// Minimal stand-in for @minecraft/server so PvP Lab logic runs in Node (tests only)
const subs = () => { const l = []; return { subscribe: (f) => { l.push(f); return f; }, fire: (e) => l.forEach((f) => f(e)), l }; };
const props = new Map();
export const world = {
  getDynamicProperty: (k) => props.get(k), setDynamicProperty: (k, v) => props.set(k, v),
  afterEvents: new Proxy({}, { get: (o, k) => (o[k] ??= subs()) }),
  beforeEvents: new Proxy({}, { get: (o, k) => (o[k] ??= subs()) }),
  getPlayers: () => [],
};
export const system = {
  currentTick: 0, _int: [], _to: [],
  runInterval(f) { this._int.push(f); return this._int.length; }, run(f) { this._to.push([this.currentTick + 1, f]); return 0; }, runTimeout(f, d = 1) { this._to.push([this.currentTick + d, f]); return 0; },
  clearRun() {}, afterEvents: new Proxy({}, { get: (o, k) => (o[k] ??= subs()) }),
  step(n = 1) { for (let i = 0; i < n; i++) { this.currentTick++; this._int.forEach((f) => f()); const due = this._to.filter(([t]) => t <= this.currentTick); this._to = this._to.filter(([t]) => t > this.currentTick); due.forEach(([, f]) => f()); } },
};
export class ItemStack { constructor(typeId, amount = 1) { this.typeId = typeId.includes(":") ? typeId : "minecraft:" + typeId; this.amount = amount; } setLore() {} }
export class BlockVolume { constructor(a, b) { this.a = a; this.b = b; } }
export const EquipmentSlot = { Head: "Head", Chest: "Chest", Legs: "Legs", Feet: "Feet" };
export const EntityComponentTypes = { Inventory: "minecraft:inventory", Equippable: "minecraft:equippable" };
export const EntityDamageCause = { entityAttack: "entityAttack" };
export const GameMode = { Survival: "Survival" };
