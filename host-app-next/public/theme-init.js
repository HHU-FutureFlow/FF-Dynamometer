'use strict';
try {
  var s = localStorage.getItem('ff-color-scheme');
  if (s === 'light' || s === 'dark') {
    var m = document.querySelector('meta[name="color-scheme"]');
    if (m) m.content = s;
  }
} catch (_) {}
