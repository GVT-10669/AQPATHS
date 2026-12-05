// FILE: worker/worker.js
// Cloudflare Worker for AQPATHS (Groq Assistant + Dynamic Telegram Alerts)
// Required secret:  wrangler secret put GROQ_API_KEY
// Recommended secret: wrangler secret put WORKER_AUTH_TOKEN

const CORS_HEADERS = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
  "Access-Control-Allow-Headers": "Content-Type, Authorization, X-API-Key",
};

const RATE_WINDOW_MS = 60_000; // 1 minute
const DEFAULT_MAX_REQUESTS = 20;
const ipHits = new Map();

function jsonResponse(data, status = 200, extraHeaders = {}) {
  return new Response(JSON.stringify(data), {
    status,
    headers: { "Content-Type": "application/json", ...CORS_HEADERS, ...extraHeaders },
  });
}

function timingSafeEqual(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || a.length !== b.length) {
    return false;
  }
  let mismatch = 0;
  for (let i = 0; i < a.length; i++) {
    mismatch |= a.charCodeAt(i) ^ b.charCodeAt(i);
  }
  return mismatch === 0;
}

function isAuthorized(request, env) {
  const expected = (env.WORKER_AUTH_TOKEN || "").trim();
  if (!expected) return true; // Enforced automatically once WORKER_AUTH_TOKEN secret is set

  const authHeader = request.headers.get("Authorization") || "";
  const bearerToken = authHeader.startsWith("Bearer ") ? authHeader.slice(7).trim() : "";
  const apiKeyHeader = (request.headers.get("X-API-Key") || "").trim();

  return timingSafeEqual(bearerToken, expected) || timingSafeEqual(apiKeyHeader, expected);
}

function checkRateLimit(request, env) {
  const maxRequests = Number(env.RATE_LIMIT_MAX) || DEFAULT_MAX_REQUESTS;
  const ip = request.headers.get("CF-Connecting-IP") || "unknown";
  const now = Date.now();

  const record = ipHits.get(ip);
  if (!record || now - record.windowStart >= RATE_WINDOW_MS) {
    ipHits.set(ip, { windowStart: now, count: 1 });
    return { allowed: true, retryAfter: 0 };
  }

  if (record.count >= maxRequests) {
    const retryAfter = Math.ceil((RATE_WINDOW_MS - (now - record.windowStart)) / 1000);
    return { allowed: false, retryAfter };
  }

  record.count += 1;
  return { allowed: true, retryAfter: 0 };
}

export default {
  async fetch(request, env) {
    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: CORS_HEADERS });
    }

    const url = new URL(request.url);
    const path = url.pathname.replace(/\/$/, "") || "/";
    const model = env.GROQ_MODEL || "openai/gpt-oss-120b";

    // Public health check for dashboard status bar
    if (request.method === "GET" && path === "/health") {
      return jsonResponse({
        ok: true,
        configured: Boolean(env.GROQ_API_KEY),
        authRequired: Boolean(env.WORKER_AUTH_TOKEN),
        model,
      });
    }

    if (request.method !== "POST") {
      return jsonResponse({ error: "Method not allowed" }, 405);
    }

    // 1) Authentication check
    if (!isAuthorized(request, env)) {
      return jsonResponse({ error: "Unauthorized. Provide a valid Bearer token or X-API-Key." }, 401);
    }

    // 2) Per-IP rate limiting
    const rate = checkRateLimit(request, env);
    if (!rate.allowed) {
      return jsonResponse(
        { error: "Rate limit exceeded. Please try again shortly." },
        429,
        { "Retry-After": String(rate.retryAfter) }
      );
    }

    // 3) Dynamic Telegram Alert route
    if (path === "/alert") {
      try {
        const { chatId, botToken, message } = await request.json();
        const token = String(botToken || env.TELEGRAM_BOT_TOKEN || "").trim();
        const targetChat = String(chatId || env.TELEGRAM_CHAT_ID || "").trim();
        const text = String(message || "").trim();

        if (!token || !targetChat || !text) {
          return jsonResponse({ error: "Missing Telegram botToken, chatId, or message." }, 400);
        }

        const tgRes = await fetch(
          `https://api.telegram.org/bot${encodeURIComponent(token)}/sendMessage`,
          {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ chat_id: targetChat, text }),
          }
        );

        const tgData = await tgRes.json();
        if (!tgRes.ok || !tgData.ok) {
          return jsonResponse(
            { error: tgData.description || "Telegram API error." },
            tgRes.status || 400
          );
        }

        return jsonResponse({ ok: true });
      } catch (err) {
        return jsonResponse({ error: err.message }, 500);
      }
    }

    // 4) Groq AI Assistant route (/chat or /)
    if (path === "/chat" || path === "/") {
      const apiKey = env.GROQ_API_KEY;
      if (!apiKey) {
        return jsonResponse({ error: "GROQ_API_KEY secret is not configured on this Worker." }, 500);
      }

      try {
        const { message, history, context } = await request.json();
        if (!message || typeof message !== "string") {
          return jsonResponse({ error: "Message is required." }, 400);
        }

        const systemPrompt = `You are the AQPATHS indoor air quality assistant. 
Sensor Data Context:
AQ Index (project relative scale, not certified AQI): ${context?.reading?.aq ?? "unknown"}
Temperature: ${context?.reading?.temperature ?? "unknown"}°C
Humidity: ${context?.reading?.humidity ?? "unknown"}%
Provide clear, helpful recommendations on indoor comfort and air quality.`;

        const messages = [
          { role: "system", content: systemPrompt },
          ...(Array.isArray(history) ? history : []).slice(-6),
          { role: "user", content: message.slice(0, 2000) },
        ];

        const groqRes = await fetch("https://api.groq.com/openai/v1/chat/completions", {
          method: "POST",
          headers: {
            "Content-Type": "application/json",
            "Authorization": `Bearer ${apiKey}`,
            "User-Agent": "AQPATHS/1.0",
          },
          body: JSON.stringify({
            model,
            messages,
            temperature: 0.7,
            max_tokens: 500,
          }),
        });

        const data = await groqRes.json();
        if (!groqRes.ok) {
          return jsonResponse({ error: data.error?.message || "Groq API error." }, groqRes.status);
        }

        const answer = data.choices?.[0]?.message?.content || "No answer returned.";
        return jsonResponse({ answer, model });
      } catch (err) {
        return jsonResponse({ error: err.message }, 500);
      }
    }

    return jsonResponse({ error: "Not found" }, 404);
  },
};