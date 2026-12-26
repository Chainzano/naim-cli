const fs = require('node:fs/promises');
const { spawn } = require('node:child_process');
const readline = require('node:readline');
const { setTimeout: delay } = require('node:timers/promises');

const root = '/opt/rc-naim';
const model = process.env.NAIM_MODEL_ID;
if (!model || !/^[A-Za-z0-9][A-Za-z0-9_.-]{0,47}$/.test(model)) throw new Error('Invalid model ID');
const host = 'http://127.0.0.1:18081';
const rawMaxTokens = process.env.NAIM_MAX_TOKENS ?? '32';
if (!/^(?:[1-9]|[12][0-9]|3[0-2])$/.test(rawMaxTokens)) throw new Error('Invalid completion token limit');
const maxTokens = Number(rawMaxTokens);

async function readPrompt() {
    const chunks = [];
    let size = 0;
    for await (const chunk of process.stdin) {
        size += chunk.length;
        if (size > 4096) throw new Error('Prompt exceeds 4096 bytes.');
        chunks.push(chunk);
    }
    const prompt = new TextDecoder('utf-8', { fatal: true })
        .decode(Buffer.concat(chunks)).replace(/\r?\n$/, '');
    if (prompt.trim() === '' || prompt.includes('\0'))
        throw new Error('A nonempty prompt without NUL bytes is required.');
    return prompt;
}

async function writeConfig(work) {
    await fs.writeFile(work + '/runtime-profiles.json',
        JSON.stringify({ profiles: { generic: {} } }));
    await fs.writeFile(work + '/active-model.json', JSON.stringify({
        model_id: model,
        served_model_name: model,
        cached_runtime_model_path: root + '/' + model + '.gguf',
    }));
    await fs.writeFile(work + '/infer.json', JSON.stringify({
        plane: { name: 'naim-gpu' },
        control: { root: work, controller_url: 'http://127.0.0.1:1' },
        inference: {
            primary_infer_node: 'local', net_if: 'lo',
            models_root: root, model_cache_dir: work,
            gguf_cache_dir: work, infer_log_dir: work,
            runtime_engine: 'llama.cpp', gpu_backend: 'cuda',
            api_port: 18081, llama_port: 18082,
            max_model_len: 512, max_num_seqs: 1,
            llama_ctx_size: 512, llama_threads: 1, llama_gpu_layers: 999,
            enable_prefix_caching: false,
        },
        gateway: { listen_host: '127.0.0.1', listen_port: 18083, server_name: 'localhost' },
        gpu_nodes: [],
    }));
}

async function startRuntime(work) {
    await writeConfig(work);
    const child = spawn(root + '/lib/ld-linux-x86-64.so.2',
        ['--library-path', root + '/lib:/usr/local/nvidia/lib:/usr/local/nvidia/lib64',
            root + '/naim-inferctl', 'launch-runtime', '--backend', 'llama',
            '--config', work + '/infer.json', '--profiles', work + '/runtime-profiles.json'],
        { stdio: ['ignore', 'pipe', 'pipe'] });
    let launchError;
    child.once('error', error => { launchError = error; });
    const exit = new Promise(resolve => child.once('close', resolve));
    const stop = () => child.kill('SIGTERM');
    process.once('SIGINT', stop);
    process.once('SIGTERM', stop);

    let cudaDevices = 0;
    let cudaModelBuffer = false;
    let offloadedLayers = 0;
    let totalLayers = 0;
    for (const stream of [child.stdout, child.stderr]) {
        readline.createInterface({ input: stream, crlfDelay: Infinity }).on('line', line => {
            process.stderr.write(line + '\n');
            const devices = line.match(/found (\d+) CUDA devices\b/);
            if (devices) cudaDevices = Number(devices[1]);
            if (/\bCUDA\d+ model buffer size\s*=/.test(line)) cudaModelBuffer = true;
            const layers = line.match(/offloaded (\d+)\/(\d+) layers to GPU\b/);
            if (layers) {
                offloadedLayers = Number(layers[1]);
                totalLayers = Number(layers[2]);
            }
        });
    }

    try {
        const deadline = Date.now() + 20000;
        while (true) {
            if (launchError) throw launchError;
            if (child.exitCode !== null || child.signalCode !== null)
                throw new Error('NAIM exited before it became ready.');
            try {
                const response = await fetch(host + '/health', { signal: AbortSignal.timeout(500) });
                if (response.ok) break;
            } catch (_) {
                // Refused connections are expected while the runtime starts.
            }
            if (Date.now() >= deadline) throw new Error('NAIM readiness timed out.');
            await delay(50);
        }
        if (cudaDevices < 1 || !cudaModelBuffer || offloadedLayers < 1 || totalLayers < offloadedLayers)
            throw new Error('NAIM CUDA layer offload was not verified.');
        return { offloadedLayers, totalLayers, exit, close };
    } catch (error) {
        await close();
        throw error;
    }

    async function close() {
        stop();
        const hardStop = setTimeout(() => child.kill('SIGKILL'), 1500);
        await exit;
        clearTimeout(hardStop);
        process.removeListener('SIGINT', stop);
        process.removeListener('SIGTERM', stop);
    }
}

async function generate(prompt, proof) {
    const response = await fetch(host + '/v1/completions', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ model, prompt, max_tokens: maxTokens, stream: false }),
        signal: AbortSignal.timeout(30000),
    });
    if (!response.ok) throw new Error('NAIM completion failed with HTTP ' + response.status);
    const result = await response.json();
    const text = result.choices?.[0]?.text;
    const tokens = result.usage?.completion_tokens;
    if (result.id !== 'cmpl-naim' || result.model !== model ||
        !Number.isInteger(tokens) || tokens <= 0 || tokens > maxTokens || typeof text !== 'string' || text.length === 0)
        throw new Error('NAIM returned no generated text.');
    process.stderr.write('NAIM_GPU offloaded_layers=' + proof.offloadedLayers +
        ' total_layers=' + proof.totalLayers + ' completion_tokens=' + tokens + '\n');
    return { output: text, completion_tokens: tokens };
}

const proofPath = '/tmp/naim-resident.json';

async function residentProof() {
    const proof = JSON.parse(await fs.readFile(proofPath, 'utf8'));
    if (proof.model !== model || !Number.isInteger(proof.offloadedLayers) ||
        !Number.isInteger(proof.totalLayers) || proof.offloadedLayers < 1 ||
        proof.totalLayers < proof.offloadedLayers)
        throw new Error('No loaded CUDA model is available.');
    const response = await fetch(host + '/health', { signal: AbortSignal.timeout(500) });
    if (!response.ok) throw new Error('Resident NAIM is unavailable.');
    return proof;
}

async function main() {
    const mode = process.argv[2];
    if (process.argv.length > 3 || (mode !== undefined && !['--serve', '--health', '--complete', '--complete-json'].includes(mode)))
        throw new Error('Usage: run.cjs [--serve|--health|--complete|--complete-json]');
    if (mode === '--health') {
        await residentProof();
        process.stdout.write(model + '\n');
        return;
    }
    if (mode === '--complete' || mode === '--complete-json') {
        const prompt = await readPrompt();
        const completion = await generate(prompt, await residentProof());
        process.stdout.write(mode === '--complete-json' ? JSON.stringify(completion) : completion.output);
        return;
    }

    const prompt = mode === '--serve' ? undefined : await readPrompt();
    const work = await fs.mkdtemp('/tmp/naim-');
    try {
        const runtime = await startRuntime(work);
        try {
            if (mode !== '--serve') {
                process.stdout.write((await generate(prompt, runtime)).output);
                return;
            }
            const { offloadedLayers, totalLayers } = runtime;
            await fs.writeFile(proofPath + '.tmp', JSON.stringify({ model, offloadedLayers, totalLayers }));
            await fs.rename(proofPath + '.tmp', proofPath);
            process.stderr.write('NAIM_RESIDENT model=' + model + ' offloaded_layers=' +
                offloadedLayers + ' total_layers=' + totalLayers + '\n');
            const code = await runtime.exit;
            if (code !== 0 && code !== null) throw new Error('Resident NAIM exited with code ' + code);
        } finally {
            if (mode === '--serve') await fs.rm(proofPath, { force: true });
            await runtime.close();
        }
    } finally {
        await fs.rm(work, { recursive: true, force: true });
    }
}

main().catch(error => {
    if (!(process.argv[2] === '--health' && error.code === 'ENOENT')) console.error(error.message);
    process.exitCode = 1;
});
