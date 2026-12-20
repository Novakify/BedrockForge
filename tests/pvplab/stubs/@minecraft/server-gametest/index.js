import { fakePlayer } from "../../../fake.js";
export function spawnSimulatedPlayer(loc, name) { const p = fakePlayer(name, loc); p.isSim = true; return p; }
