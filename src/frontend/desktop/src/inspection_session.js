// Only one outstanding read per active panel. A late response from a previous
// tab, selection, or socket cannot replace the new panel's content.
export class InspectionSession {
  constructor(send, panels, display) {
    this.send = send;
    this.panels = panels;
    this.display = display;
    this.view = 'home';
    this.version = null;
    this.serial = 0;
    this.hidden = false;
    this.clear();
  }

  clear(keepSession = false) {
    clearTimeout(this.timer);
    this.pending = null;
    if (!keepSession) this.epoch = null;
    this.hasDisplay = false;
    this.hasCatalog = false;
    this.id = '';
    this.focusId = '';
    this.capturing = false;
    this.panels.reset(keepSession);
  }

  open(view, focusId = '', capture = false) {
    this.clear(!capture);
    this.view = view;
    this.focusId = focusId;
    this.capturing = capture && view === 'selection' && this.version >= 1;
    this.start();
  }

  setVersion(version) {
    if (this.version === version) return;
    this.version = version;
    this.clear();
    this.start();
  }

  setHidden(hidden) {
    this.hidden = hidden;
    if (this.capturing) return;
    clearTimeout(this.timer);
    this.pending = null;
    if (!hidden) this.request();
  }

  start() {
    if (this.view === 'home') return;
    if (this.version === null) return this.display('offline');
    if (this.version < 1) return this.display('unsupported');
    if (this.view === 'selection' && this.panels.resumeSelection?.()) {
      this.hasDisplay = true;
      this.display('snapshot');
    } else {
      this.display('loading');
    }
    this.request();
  }

  refresh() {
    clearTimeout(this.timer);
    this.pending = null;
    if (this.view === 'catalog') {
      this.hasCatalog = false;
      this.id = '';
    }
    if (!this.hasDisplay) this.display('loading');
    this.request(true);
  }

  select(id) {
    if (this.view !== 'catalog' || !this.hasCatalog || id === this.id) return;
    this.id = id;
    if (!this.pending) this.request();
  }

  request(force = false) {
    if (this.view === 'home' || (this.hidden && !this.capturing) ||
        !this.version || this.pending) return;
    clearTimeout(this.timer);
    const view = this.hasCatalog ? 'status' : this.view;
    const serial = ++this.serial;
    const request = { view, serial };
    if (view === 'status') request.id = this.id;
    if (force && view === 'catalog') request.refresh = true;
    if (!this.send(request)) {
      this.setVersion(null);
      return;
    }
    this.pending = request;
    this.timer = setTimeout(() => {
      this.pending = null;
      this.capturing = false;
      this.display(this.hasDisplay ? 'stale' : 'timeout');
      this.timer = setTimeout(() => this.request(), 2000);
    }, view === 'catalog' ? 12000 : 4500);
  }

  accept(message) {
    const sent = this.pending;
    if (!sent || message.serial !== sent.serial || message.view !== sent.view) return;
    clearTimeout(this.timer);
    this.pending = null;
    if (!message.val || !message.epoch) {
      this.clear();
      this.display('waiting');
      this.timer = setTimeout(() => this.request(), 1200);
      return;
    }
    if (this.epoch !== null && message.epoch !== this.epoch) {
      this.clear();
      if (sent.view === 'status') return this.start();
    }
    this.epoch = message.epoch;
    this.hasDisplay = true;
    this.display('ready', message);
    if (sent.view === 'catalog') {
      this.hasCatalog = true;
      this.panels.catalog(message.val, this.focusId, message.present, this.epoch);
      this.focusId = '';
    } else if (sent.view === 'status') {
      if (sent.id !== this.id) return this.request();
      this.panels.status(message.val, message.present);
    } else {
      this.panels[sent.view](message.val, message.frame, this.capturing);
      this.capturing = false;
    }
    if (!this.pending && !this.hidden) {
      this.timer = setTimeout(() => this.request(), this.hasCatalog ? 1200 : 600);
    }
  }
}
