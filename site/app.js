// Gaaju site: the lens ring, the aperture ring, the chart comparison and the copy button.
(function () {
  'use strict';

  var calm = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  // A ring is a row of radio buttons in a scroller. Whatever sits under the red index mark is
  // selected: clicking a name turns the ring to it, and turning the ring selects what it stops on.
  function ring(root) {
    var track = root.querySelector('.ring__track');
    var radios = Array.prototype.slice.call(root.querySelectorAll('input[type=radio]'));
    var frame = document.getElementById(root.getAttribute('data-frame'));
    var caption = document.getElementById(root.getAttribute('data-caption'));
    var shots = {};
    Array.prototype.forEach.call(frame.querySelectorAll('img'), function (img) { shots[img.getAttribute('data-key')] = img; });
    var turning = false, turnTimer = 0, settleTimer = 0;

    function load(img) {
      var base = img.getAttribute('data-src');
      if (!base) return;
      img.removeAttribute('data-src');
      if (img.hasAttribute('data-single')) {
        img.src = base + '.webp';
      } else {
        img.sizes = '100vw';
        img.srcset = base + '-960.webp 960w, ' + base + '.webp 1920w';
        img.src = base + '.webp';
      }
    }

    function show(key) {
      var img = shots[key];
      if (!img) return;
      load(img);
      var reveal = function () {
        if (current().value !== key) return;   // the ring moved on while this frame loaded
        Object.keys(shots).forEach(function (k) { shots[k].classList.toggle('is-on', k === key); });
      };
      if (img.complete && img.naturalWidth) reveal();
      else img.addEventListener('load', reveal, { once: true });
    }

    function current() {
      for (var i = 0; i < radios.length; i++) if (radios[i].checked) return radios[i];
      return radios[0];
    }

    function centre(input, smooth) {
      var item = input.parentElement;
      var left = item.offsetLeft + item.offsetWidth / 2 - track.clientWidth / 2;
      turning = true;
      clearTimeout(turnTimer);
      turnTimer = setTimeout(function () { turning = false; }, smooth ? 700 : 80);
      track.scrollTo({ left: left, behavior: smooth && !calm ? 'smooth' : 'auto' });
    }

    function select(input, turn) {
      input.checked = true;
      radios.forEach(function (r) { r.parentElement.classList.toggle('is-on', r === input); });
      if (caption) caption.textContent = input.getAttribute('data-caption');
      show(input.value);
      if (turn) centre(input, true);
    }

    radios.forEach(function (r) {
      r.addEventListener('change', function () { if (r.checked) select(r, true); });
    });

    track.addEventListener('scroll', function () {
      if (turning) return;
      clearTimeout(settleTimer);
      settleTimer = setTimeout(function () {
        var mid = track.scrollLeft + track.clientWidth / 2, best = null, gap = Infinity;
        radios.forEach(function (r) {
          var item = r.parentElement, d = Math.abs(item.offsetLeft + item.offsetWidth / 2 - mid);
          if (d < gap) { gap = d; best = r; }
        });
        if (best && !best.checked) select(best, false);
      }, 110);
    }, { passive: true });

    Array.prototype.forEach.call(root.querySelectorAll('.ring__step'), function (btn) {
      btn.addEventListener('click', function () {
        var i = radios.indexOf(current()) + Number(btn.getAttribute('data-step'));
        if (i >= 0 && i < radios.length) select(radios[i], true);
      });
    });

    var settle = function () { centre(current(), false); };
    select(current(), false);
    settle();
    window.addEventListener('resize', settle);
    if (document.fonts && document.fonts.ready) document.fonts.ready.then(settle);

    // Fetch the other frames once the page has loaded, so turning the ring is instant
    return function warm() {
      Object.keys(shots).forEach(function (k) { load(shots[k]); });
    };
  }

  var warmers = Array.prototype.map.call(document.querySelectorAll('.ring'), ring);
  var warmAll = function () { warmers.forEach(function (w) { w(); }); };
  if (document.readyState === 'complete') setTimeout(warmAll, 300);
  else window.addEventListener('load', function () { setTimeout(warmAll, 300); });

  // Chart: a range input laid over the picture moves the split
  var compare = document.getElementById('chart-compare');
  if (compare) {
    var range = compare.querySelector('.compare__range');
    var place = function () { compare.style.setProperty('--pos', range.value + '%'); };
    range.addEventListener('input', place);
    place();
    var lensShot = document.getElementById('chart-lens');
    Array.prototype.forEach.call(document.querySelectorAll('input[name=strength]'), function (r) {
      r.addEventListener('change', function () {
        if (r.checked) lensShot.src = '/assets/img/chart-measured-' + r.value + '.webp';
      });
    });
  }

  // On Windows, offer the Windows download first and point Install at its steps
  var ua = navigator.userAgentData;
  var onWindows = ua && ua.platform ? ua.platform === 'Windows' : /Windows/.test(navigator.userAgent);
  if (onWindows) {
    Array.prototype.forEach.call(document.querySelectorAll('.get__buttons'), function (group) {
      var win = group.querySelector('[data-os=windows]'), mac = group.querySelector('[data-os=mac]');
      if (!win || !mac) return;
      group.insertBefore(win, mac);
      win.classList.remove('button--alt');
      mac.classList.add('button--alt');
    });
    var install = document.querySelector('[data-install-link]');
    if (install) install.setAttribute('href', '#install-windows');
  }

  // Copy the Terminal commands
  Array.prototype.forEach.call(document.querySelectorAll('.copy'), function (btn) {
    btn.addEventListener('click', function () {
      var text = document.getElementById(btn.getAttribute('data-copy')).textContent;
      var done = function () {
        btn.textContent = 'Copied';
        setTimeout(function () { btn.textContent = 'Copy'; }, 1600);
      };
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(text).then(done, function () { btn.textContent = 'Select the text to copy'; });
      } else {
        btn.textContent = 'Select the text to copy';
      }
    });
  });
})();
