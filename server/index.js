const http = require('http');
const fs = require('fs');
const path = require('path');

const PORT = process.env.PORT || 80;

const items = [];
const bins = [];

function resetState() {
    items.length = 0;
    bins.length = 0;
}

function sendJson(res, statusCode, payload) {
    res.writeHead(statusCode, {
        'Content-Type': 'application/json',
        'Access-Control-Allow-Origin': '*',
        'Access-Control-Allow-Methods': 'GET, POST, OPTIONS',
        'Access-Control-Allow-Headers': 'Content-Type',
        'Access-Control-Allow-Private-Network': 'true'
    });
    res.end(JSON.stringify(payload));
}

function validateItem(item) {
    if (typeof item !== 'object' || item === null) {
        return 'Payload must be a JSON object';
    }

    if (typeof item.bin_id !== 'number' || !Number.isFinite(item.bin_id)) {
        return 'bin_id must be a number';
    }

    if (typeof item.bin_slot !== 'number' || !Number.isFinite(item.bin_slot)) {
        return 'bin_slot must be a number';
    }

    if (typeof item.item_name !== 'string') {
        return 'item_name must be a string';
    }

    if (typeof item.item_condition !== 'string') {
        return 'item_condition must be a string';
    }

    if (typeof item.item_use_cases !== 'string') {
        return 'item_use_cases must be a string';
    }

    if (typeof item.image !== 'string') {
        return 'image must be a string (base64 encoded)';
    }

    return null;
}

function validateBin(bin) {
    if (typeof bin !== 'object' || bin === null) {
        return 'Payload must be a JSON object';
    }

    if (typeof bin.bin_id !== 'number' || !Number.isFinite(bin.bin_id)) {
        return 'bin_id must be a number';
    }

    if (typeof bin.bin_name !== 'string') {
        return 'bin_name must be a string';
    }

    if (typeof bin.bin_location !== 'string') {
        return 'bin_location must be a string';
    }

    return null;
}

function parseJsonBody(req) {
    return new Promise((resolve, reject) => {
        let data = '';

        req.on('data', chunk => {
            data += chunk;
        });

        req.on('end', () => {
            if (!data) {
                reject(new Error('Request body is required'));
                return;
            }

            try {
                resolve(JSON.parse(data));
            } catch {
                reject(new Error('Invalid JSON payload'));
            }
        });

        req.on('error', () => {
            reject(new Error('Error while reading request body'));
        });
    });
}

const server = http.createServer(async (req, res) => {
    const urlPath = req.url ? req.url.split('?')[0] : '';

    if (req.method === 'OPTIONS') {
        res.writeHead(204, {
            'Access-Control-Allow-Origin': '*',
            'Access-Control-Allow-Methods': 'GET, POST, OPTIONS',
            'Access-Control-Allow-Headers': 'Content-Type',
            'Access-Control-Allow-Private-Network': 'true'
        });
        res.end();
        return;
    }

    if (req.method === 'GET' && urlPath === '/list') {
        sendJson(res, 200, items);
        return;
    }

    if (req.method === 'GET' && urlPath === '/list_bin') {
        sendJson(res, 200, bins);
        return;
    }

    if (urlPath === '/reset') {
        resetState();
        sendJson(res, 200, { message: 'State reset' });
        return;
    }

    if (req.method === 'POST' && urlPath === '/add') {
        try {
            const payload = await parseJsonBody(req);

            // Normalize image data to avoid 431 errors on client
            if (payload.image && typeof payload.image === 'string' && !payload.image.startsWith('data:') && !payload.image.startsWith('http')) {
                payload.image = `data:image/jpeg;base64,${payload.image}`;
            }

            const validationError = validateItem(payload);

            if (validationError) {
                sendJson(res, 400, { error: validationError });
                return;
            }

            const occupiedBinSlot = items.find(
                item => item.bin_id === payload.bin_id && item.bin_slot === payload.bin_slot
            );

            if (occupiedBinSlot) {
                sendJson(res, 409, { error: 'bin_id and bin_slot are already occupied' });
                return;
            }

            const existingItem = items.find(
                item =>
                    item.bin_id === payload.bin_id &&
                    item.bin_slot === payload.bin_slot &&
                    item.item_name === payload.item_name &&
                    item.item_condition === payload.item_condition &&
                    item.item_use_cases === payload.item_use_cases &&
                    item.image === payload.image
            );

            if (existingItem) {
                sendJson(res, 409, { error: 'Duplicate item is not allowed' });
                return;
            }

            items.push(payload);
            sendJson(res, 201, { message: 'Item added', item: payload });
        } catch (error) {
            sendJson(res, 400, { error: error.message });
        }
        return;
    }

    if (req.method === 'POST' && urlPath === '/register_bin') {
        try {
            const payload = await parseJsonBody(req);
            const validationError = validateBin(payload);

            if (validationError) {
                sendJson(res, 400, { error: validationError });
                return;
            }

            const existingBin = bins.find(bin => bin.bin_id === payload.bin_id);

            if (existingBin) {
                sendJson(res, 409, { error: 'bin_id is already registered' });
                return;
            }

            bins.push(payload);
            sendJson(res, 201, { message: 'Bin registered', bin: payload });
        } catch (error) {
            sendJson(res, 400, { error: error.message });
        }
        return;
    }

    if (req.method === 'POST' && urlPath === '/remove') {
        try {
            const payload = await parseJsonBody(req);
            const validationError = validateItem(payload);

            if (validationError) {
                sendJson(res, 400, { error: validationError });
                return;
            }

            const index = items.findIndex(
                item =>
                    item.bin_id === payload.bin_id &&
                    item.bin_slot === payload.bin_slot &&
                    item.item_name === payload.item_name &&
                    item.item_condition === payload.item_condition &&
                    item.item_use_cases === payload.item_use_cases &&
                    item.image === payload.image
            );

            if (index === -1) {
                sendJson(res, 404, { error: 'Item not found' });
                return;
            }

            const [removedItem] = items.splice(index, 1);
            sendJson(res, 200, { message: 'Item removed', item: removedItem });
        } catch (error) {
            sendJson(res, 400, { error: error.message });
        }
        return;
    }

    // Serve static files from frontend/build
    const buildDir = path.join(__dirname, 'frontend', 'build');
    let filePath = path.join(buildDir, urlPath === '/' ? 'index.html' : urlPath);

    // Security check: ensure the resolved path is within buildDir
    const resolvedPath = path.resolve(filePath);
    if (!resolvedPath.startsWith(buildDir)) {
        sendJson(res, 403, { error: 'Forbidden' });
        return;
    }

    fs.stat(filePath, (err, stats) => {
        if (err || !stats.isFile()) {
            // If file not found, try serving index.html for SPA routing
            filePath = path.join(buildDir, 'index.html');
        }

        fs.readFile(filePath, (err, data) => {
            if (err) {
                sendJson(res, 404, { error: 'File not found' });
                return;
            }

            // Determine content type based on file extension
            const ext = path.extname(filePath).toLowerCase();
            const contentTypes = {
                '.html': 'text/html',
                '.js': 'application/javascript',
                '.css': 'text/css',
                '.json': 'application/json',
                '.png': 'image/png',
                '.jpg': 'image/jpeg',
                '.gif': 'image/gif',
                '.svg': 'image/svg+xml',
                '.ico': 'image/x-icon'
            };

            const contentType = contentTypes[ext] || 'application/octet-stream';

            res.writeHead(200, {
                'Content-Type': contentType,
                'Access-Control-Allow-Origin': '*'
            });
            res.end(data);
        });
    });
});

server.listen(PORT, () => {
    console.log(`Server running on http://localhost:${PORT}`);
});
