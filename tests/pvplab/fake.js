// A fake player/entity good enough for the coach and bot brain
export function fakePlayer(name, loc = { x: 0, y: 121, z: 0 }) {
  const inv = { size: 36, items: [], clearAll() { this.items = []; }, setItem(i, it) { this.items[i] = it; }, getItem(i) { return this.items[i]; } };
  const p = {
    name, id: name + Math.random(), typeId: "minecraft:player", isValid: true, isOnGround: true, isSprinting: false,
    location: { ...loc }, dimension: { getBlock: () => ({ isAir: false }), runCommand() {}, fillBlocks() {}, spawnParticle() { p.particles++; } },
    selectedSlotIndex: 0, tags: new Set(), msgs: [], props: new Map(), moves: [], jumps: 0, attacks: 0,
    addTag(t) { this.tags.add(t); }, hasTag(t) { return this.tags.has(t); }, removeTag(t) { this.tags.delete(t); },
    sendMessage(m) { this.msgs.push(m); }, getDynamicProperty(k) { return this.props.get(k); }, setDynamicProperty(k, v) { this.props.set(k, v); },
    getComponent(k) { if (k === "minecraft:inventory") return { container: inv }; if (k === "minecraft:equippable") return { setEquipment() {} }; if (k === "minecraft:health") return { currentValue: 20, resetToMaxValue() {} }; },
    addEffect() {}, getEffect() { return undefined; }, teleport(l) { this.location = { ...l }; },
    onScreenDisplay: { bar: "", setActionBar(t) { this.bar = t; }, setTitle() {} },
    lookAtLocation() {}, lookAtEntity() {}, moveRelative(a, b) { this.moves.push([a, b]); }, stopMoving() {}, jump() { this.jumps++; this.isOnGround = false; return true; },
    attack() { this.attacks++; return true; }, attackEntity() { return true; }, disconnect() { this.isValid = false; }, respawn() { return true; }, kill() {},
    setSpawnPoint() {}, sounds: [], playSound(id, o) { this.sounds.push([id, o?.pitch ?? 1]); },
    view: { x: 0, y: 0, z: 1 }, getViewDirection() { return this.view; }, getHeadLocation() { return { x: this.location.x, y: this.location.y + 1.62, z: this.location.z }; },
    particles: 0, getVelocity() { return { x: 0, y: 0, z: 0 }; },
  };
  return p;
}
