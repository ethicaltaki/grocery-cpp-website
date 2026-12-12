
import { initializeApp } from "https://www.gstatic.com/firebasejs/13.4.0/firebase-app.js";
import { getAuth, signInWithEmailAndPassword, onAuthStateChanged, signOut } from "https://www.gstatic.com/firebasejs/13.4.0/firebase-auth.js";

// Firebase Configuration
const firebaseConfig = {
  apiKey: "AIzaSyC2rGpBiNkmPPqrhjksLS9oS0KGJ3yw6gM",
  authDomain: "grocery-store-255d7.firebaseapp.com",
  projectId: "grocery-store-255d7",
  appId: "1:618150651967:web:2e7bc0ae1e85935f55708a"
};

// C++ Backend URL
const API_BASE = "https://grocery-cpp-website.onrender.com";

const $ = id => document.getElementById(id);
const money = n => new Intl.NumberFormat("en-IN", {
  style: "currency",
  currency: "INR"
}).format(Number(n || 0));

let auth, user = null, products = {}, cart = {};

function safe(s) {
  return String(s).replace(/[&<>"']/g, c => ({
    "&": "&amp;",
    "<": "&lt;",
    ">": "&gt;",
    '"': "&quot;",
    "'": "&#39;"
  }[c]));
}

function status(t, ok = false) {
  $("connection").textContent = t;
  $("connection").classList.toggle("ok", ok);
}

async function api(path, options = {}) {
  const token = await user.getIdToken();

  const response = await fetch(API_BASE + path, {
    ...options,
    headers: {
      "Content-Type": "application/json",
      "Authorization": "Bearer " + token,
      ...(options.headers || {})
    }
  });

  const data = await response.json().catch(() => ({
    error: "Invalid server response"
  }));

  if (!response.ok) {
    throw new Error(data.error || `Server error ${response.status}`);
  }

  return data;
}

// PRODUCT DISPLAY WITH IMAGES
function renderProducts() {
  const entries = Object.entries(products)
    .sort((a, b) => Number(a[0]) - Number(b[0]));

  $("productCount").textContent = `${entries.length} items`;

  $("products").innerHTML = entries.map(([id, p]) => {
    const qty = cart[id] || 0;
    const stock = Number(p.stock || 0);

    return `
      <article class="product">

        <img
          src="${safe(p.imageUrl || '')}"
          alt="${safe(p.name || 'Product')}"
          onerror="this.onerror=null;this.src='https://placehold.co/600x400?text=Image+Unavailable'"
          style="width:100%;height:160px;object-fit:cover;border-radius:10px;margin-bottom:10px;"
        >

        <h3>${safe(p.name || "Product")}</h3>

        <div class="price">${money(p.price)}</div>

        <div class="stock">
          ${stock} in stock${qty ? ` · ${qty} in cart` : ""}
        </div>

        <div class="actions">
          <button
            class="outline"
            data-act="minus"
            data-id="${id}"
            ${qty <= 0 ? "disabled" : ""}
          >−</button>

          <button
            class="add"
            data-act="plus"
            data-id="${id}"
            ${qty >= stock ? "disabled" : ""}
          >Add +</button>
        </div>

      </article>
    `;
  }).join("") || '<p class="muted">No products available.</p>';
}

// CART DISPLAY
function renderCart() {
  const entries = Object.entries(cart).filter(([, q]) => q > 0);

  $("cart").innerHTML = entries.length
    ? entries.map(([id, q]) => {
        const p = products[id] || {};

        return `
          <div class="cartrow">
            <div>
              <strong>${safe(p.name || "Product")}</strong>
              <small>
                ${money(p.price)} each · ${money(Number(p.price || 0) * q)}
              </small>
            </div>

            <div class="qty">
              <button data-act="minus" data-id="${id}">−</button>
              <b>${q}</b>
              <button
                data-act="plus"
                data-id="${id}"
                ${q >= Number(p.stock || 0) ? "disabled" : ""}
              >+</button>
            </div>
          </div>
        `;
      }).join("")
    : '<p class="muted">Cart is empty.</p>';

  const count = entries.reduce((s, [, q]) => s + q, 0);

  const subtotal = entries.reduce(
    (s, [id, q]) => s + Number(products[id]?.price || 0) * q,
    0
  );

  const gst = subtotal * 0.05;

  $("items").textContent = count;
  $("subtotal").textContent = money(subtotal);
  $("gst").textContent = money(gst);
  $("grand").textContent = money(subtotal + gst);

  $("checkout").disabled = !entries.length;
}

// QUANTITY ADJUSTMENT
function adjust(id, delta) {
  const next = (cart[id] || 0) + delta;

  if (next < 0 || next > Number(products[id]?.stock || 0)) return;

  if (next === 0) {
    delete cart[id];
  } else {
    cart[id] = next;
  }

  renderProducts();
  renderCart();
}

function bindAdjust(host) {
  host.addEventListener("click", e => {
    const b = e.target.closest("button[data-act]");
    if (b) {
      adjust(b.dataset.id, b.dataset.act === "plus" ? 1 : -1);
    }
  });
}

bindAdjust($("products"));
bindAdjust($("cart"));

// LOAD PRODUCTS
async function loadProducts() {
  products = await api("/api/products");

  renderProducts();
  renderCart();

  status("C++ backend connected", true);
}

// LOAD BILLS
async function loadBills() {
  const data = await api("/api/bills");

  const bills = Object.entries(data || {})
    .map(([id, b]) => ({ id, ...b }))
    .sort((a, b) => Number(b.timestamp || 0) - Number(a.timestamp || 0))
    .slice(0, 10);

  $("bills").innerHTML = bills.length
    ? bills.map(b => `
        <div class="billrow">
          <div>
            <strong>${safe(b.customerName || "Customer")}</strong>
            <small>
              ${new Date(Number(b.timestamp || 0) * 1000).toLocaleString("en-IN")}
              · ${Number(b.totalItems || 0)} items
            </small>
          </div>

          <div class="billamount">${money(b.finalAmount)}</div>
        </div>
      `).join("")
    : '<p class="muted">No bills saved yet.</p>';
}

// LOGIN
$("loginForm").addEventListener("submit", async e => {
  e.preventDefault();
  $("loginError").textContent = "";

  try {
    await signInWithEmailAndPassword(
      auth,
      $("email").value.trim(),
      $("password").value
    );
  } catch (err) {
    $("loginError").textContent = err.message;
  }
});

// LOGOUT
$("logout").addEventListener("click", () => signOut(auth));

// CLEAR CART
$("clear").addEventListener("click", () => {
  cart = {};
  renderProducts();
  renderCart();
  $("notice").textContent = "";
});

// CHECKOUT
$("checkout").addEventListener("click", async () => {
  const customerName = $("customer").value.trim();

  if (!customerName) {
    $("notice").textContent = "Enter customer name first.";
    return;
  }

  const items = {};

  Object.entries(cart).forEach(([id, q]) => {
    if (q > 0) items[id] = q;
  });

  if (!Object.keys(items).length) return;

  $("checkout").disabled = true;
  $("checkout").textContent = "Processing…";
  $("notice").textContent = "";

  try {
    const result = await api("/api/checkout", {
      method: "POST",
      body: JSON.stringify({ customerName, items })
    });

    $("notice").textContent =
      `${result.message} Total: ${money(result.bill.finalAmount)}`;

    cart = {};
    $("customer").value = "";

    await loadProducts();
    await loadBills();

  } catch (err) {
    $("notice").textContent = err.message;
  } finally {
    $("checkout").textContent = "Complete sale";
    renderCart();
  }
});

// FIREBASE AUTHENTICATION
try {
  if (
    firebaseConfig.apiKey.startsWith("PASTE_") ||
    firebaseConfig.appId.startsWith("PASTE_") ||
    API_BASE.includes("YOUR-RENDER")
  ) {
    status("Configuration required");
    $("loginError").textContent =
      "Add Firebase Web App config and your deployed C++ backend URL in frontend/app.js.";

  } else {
    const app = initializeApp(firebaseConfig);
    auth = getAuth(app);

    onAuthStateChanged(auth, async current => {
      user = current;

      if (current) {
        $("loginPanel").hidden = true;
        $("dashboard").hidden = false;
        $("userEmail").textContent = current.email || "Admin";

        status("Connecting…");

        try {
          await loadProducts();
          await loadBills();
        } catch (err) {
          status("Backend connection failed");
          $("notice").textContent = err.message;
        }

      } else {
        $("loginPanel").hidden = false;
        $("dashboard").hidden = true;
        status("Signed out");
        products = {};
        cart = {};
      }
    });
  }

} catch (err) {
  status("Setup error");
  $("loginError").textContent = err.message;
}
