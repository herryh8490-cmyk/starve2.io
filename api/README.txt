== API (optional, Node.js >= 22.13) ==
cd api
npm ci
DEV=1 NODE_SECRET=test-secret node server.js
# Uses built-in node:sqlite; creates ./data/accounts.db automatically on first run.
# Set LOGIN_METHODS=password for local testing without Google OAuth (codes print to console in DEV=1).