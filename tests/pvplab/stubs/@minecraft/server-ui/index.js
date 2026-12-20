class F { constructor() { return new Proxy(this, { get: (o, k) => k === "show" ? async () => ({ canceled: true }) : () => o.p ?? (o.p = new Proxy(o, { get: (oo, kk) => kk === "show" ? async () => ({ canceled: true }) : () => oo.p })) }); } }
export class ActionFormData extends F {} export class ModalFormData extends F {}
