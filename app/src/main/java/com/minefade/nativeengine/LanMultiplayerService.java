package com.minefade.nativeengine;

import android.content.Context;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.net.wifi.WifiManager;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.Closeable;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.ArrayDeque;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.LinkedHashMap;
import java.util.Iterator;
import java.util.UUID;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * Local Minefade cooperative transport.
 *
 * Discovery uses Android NSD/mDNS. A small TCP session carries player transforms
 * and authoritative block edits. This class never touches OpenGL or native world
 * state directly; snapshots are consumed by MinefadeSurfaceView on the GL thread.
 */
public final class LanMultiplayerService implements Closeable {
    private static final String TAG = "MinefadeLAN";
    private static final String SERVICE_TYPE = "_minefade._tcp.";
    private static final int PROTOCOL_VERSION = 4;
    private static final int MAX_PLAYERS = 8;
    private static final int MAX_HOST_BLOCK_JOURNAL = 16384;
    private static final long STATE_INTERVAL_NS = 50_000_000L;
    private static final long INTERPOLATION_DELAY_NS = 110_000_000L;

    public interface Listener {
        void onStatus(String status);
        void onGamesChanged(List<GameInfo> games);
        void onConnected(int localPlayerId);
        void onDisconnected(String reason);
        default void onChatMessage(String player, String message) { }
    }

    public static final class GameInfo {
        public final String name;
        public final String host;
        public final int port;
        public final String contentFingerprint;
        public final long worldSeed;
        public final int gameMode;
        public final boolean allowCheats;
        public final boolean starterChest;
        public final boolean flatWorld;
        public final int difficulty;
        public final boolean generateStructures;

        GameInfo(String name, String host, int port, String contentFingerprint,
                 long worldSeed, int gameMode, boolean allowCheats, boolean starterChest,
                 boolean flatWorld, int difficulty, boolean generateStructures) {
            this.name = name == null || name.isEmpty() ? "Partida Minefade" : name;
            this.host = host;
            this.port = port;
            this.contentFingerprint = contentFingerprint == null ? "" : contentFingerprint;
            this.worldSeed = worldSeed;
            this.gameMode = Math.max(WorldManager.SURVIVAL, Math.min(WorldManager.ADVENTURE, gameMode));
            this.allowCheats = allowCheats;
            this.starterChest = starterChest;
            this.flatWorld = flatWorld;
            this.difficulty = Math.max(0, Math.min(3, difficulty));
            this.generateStructures = generateStructures;
        }

        @Override public String toString() {
            return name + " · " + host;
        }
    }

    private static final class RemotePlayer {
        private static final class Snapshot {
            final long timeNs;
            final float x, y, z, yaw, moveX, moveY;
            Snapshot(long timeNs, float x, float y, float z, float yaw, float moveX, float moveY) {
                this.timeNs = timeNs;
                this.x = x; this.y = y; this.z = z; this.yaw = yaw;
                this.moveX = moveX; this.moveY = moveY;
            }
        }

        final int id;
        final String name;
        private final ArrayDeque<Snapshot> snapshots = new ArrayDeque<>();

        RemotePlayer(int id, String name, float x, float y, float z, float yaw,
                     float moveX, float moveY) {
            this.id = id;
            this.name = name;
            snapshots.addLast(new Snapshot(System.nanoTime(), x, y, z, yaw, moveX, moveY));
        }

        synchronized void update(RemotePlayer next) {
            Snapshot value = next.latest();
            snapshots.addLast(new Snapshot(System.nanoTime(), value.x, value.y, value.z,
                    value.yaw, value.moveX, value.moveY));
            while (snapshots.size() > 6) snapshots.removeFirst();
        }

        private Snapshot latest() {
            Snapshot value = snapshots.peekLast();
            return value == null ? new Snapshot(System.nanoTime(), 0, 0, 0, 0, 0, 0) : value;
        }

        synchronized float[] sample(long nowNs) {
            if (snapshots.isEmpty()) return new float[6];
            final long renderTime = nowNs - INTERPOLATION_DELAY_NS;
            while (snapshots.size() > 2) {
                Snapshot second = null;
                int index = 0;
                for (Snapshot item : snapshots) {
                    if (index++ == 1) { second = item; break; }
                }
                if (second == null || second.timeNs > renderTime) break;
                snapshots.removeFirst();
            }
            Snapshot a = snapshots.peekFirst();
            Snapshot b = null;
            int index = 0;
            for (Snapshot item : snapshots) {
                if (index++ == 1) { b = item; break; }
            }
            if (a == null) return new float[6];
            if (b == null || renderTime <= a.timeNs) return values(a);
            if (renderTime >= b.timeNs) return values(b);
            final float alpha = Math.max(0.0f, Math.min(1.0f,
                    (renderTime - a.timeNs) / (float) Math.max(1L, b.timeNs - a.timeNs)));
            try {
                float[] rustResult = NativeBridge.nativeInterpolateLanState(
                        values(a), values(b), alpha);
                if (rustResult != null && rustResult.length == 6) return rustResult;
            } catch (LinkageError ignored) {
                // The Rust core is required for validated releases; retain safe interpolation
                // only as a development fallback while native libraries are being rebuilt.
            }
            float yawDelta = b.yaw - a.yaw;
            while (yawDelta > Math.PI) yawDelta -= (float) (Math.PI * 2.0);
            while (yawDelta < -Math.PI) yawDelta += (float) (Math.PI * 2.0);
            return new float[] {
                    lerp(a.x, b.x, alpha), lerp(a.y, b.y, alpha), lerp(a.z, b.z, alpha),
                    a.yaw + yawDelta * alpha, lerp(a.moveX, b.moveX, alpha),
                    lerp(a.moveY, b.moveY, alpha)
            };
        }

        private static float[] values(Snapshot s) {
            return new float[] {s.x, s.y, s.z, s.yaw, s.moveX, s.moveY};
        }

        private static float lerp(float a, float b, float t) {
            return a + (b - a) * t;
        }
    }

    private static final class Peer {
        final int id;
        final String name;
        final String identity;
        final Socket socket;
        final BufferedWriter writer;

        Peer(int id, String name, String identity, Socket socket, BufferedWriter writer) {
            this.id = id;
            this.name = name;
            this.identity = identity;
            this.socket = socket;
            this.writer = writer;
        }

        synchronized void send(String message) throws IOException {
            writer.write(message);
            writer.newLine();
            writer.flush();
        }

        synchronized void sendBatch(List<String> messages) throws IOException {
            for (String message : messages) {
                writer.write(message);
                writer.newLine();
            }
            writer.flush();
        }

        void close() {
            try { socket.close(); } catch (IOException ignored) { }
        }
    }

    private final Context appContext;
    private final String localPlayerIdentity;
    private final NsdManager nsdManager;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService io = Executors.newCachedThreadPool();
    private final Map<String, GameInfo> discoveredGames = new ConcurrentHashMap<>();
    private final Map<Integer, Peer> peers = new ConcurrentHashMap<>();
    private final Map<Integer, RemotePlayer> remotePlayers = new ConcurrentHashMap<>();
    private final Map<Integer, String> playerNames = new ConcurrentHashMap<>();
    private final ConcurrentLinkedQueue<int[]> inboundBlockEdits = new ConcurrentLinkedQueue<>();
    private final Object hostBlockJournalLock = new Object();
    // Latest change per cell, retained for clients that reconnect during this host session.
    private final LinkedHashMap<String, int[]> hostBlockJournal = new LinkedHashMap<>();
    private final AtomicInteger nextPlayerId = new AtomicInteger(1);
    private final AtomicInteger discoveryGeneration = new AtomicInteger();
    private final Object clientWriteLock = new Object();

    private volatile Listener listener;
    private volatile ServerSocket serverSocket;
    private volatile Socket clientSocket;
    private volatile BufferedWriter clientWriter;
    private volatile NsdManager.RegistrationListener registrationListener;
    private volatile NsdManager.DiscoveryListener discoveryListener;
    private volatile WifiManager.MulticastLock multicastLock;
    private volatile boolean hosting;
    private volatile boolean connected;
    private volatile boolean closed;
    private volatile int localPlayerId = -1;
    private volatile long lastStateSentNs;
    private volatile String playerName = "Jugador";
    private volatile String advertisedName = "Minefade";
    private volatile String contentFingerprint = "";
    private volatile long advertisedWorldSeed = 0x4D464445L;
    private volatile int advertisedGameMode = WorldManager.SURVIVAL;
    private volatile boolean advertisedAllowCheats;
    private volatile boolean advertisedStarterChest;
    private volatile boolean advertisedFlatWorld;
    private volatile int advertisedDifficulty = 2;
    private volatile boolean advertisedGenerateStructures = true;

    public LanMultiplayerService(Context context) {
        appContext = context.getApplicationContext();
        android.content.SharedPreferences preferences = appContext.getSharedPreferences(
                "minefade_security", Context.MODE_PRIVATE);
        String identity = preferences.getString("player_identity", "");
        if (!identity.matches("[0-9a-f]{32}")) {
            identity = UUID.randomUUID().toString().replace("-", "").toLowerCase(Locale.ROOT);
            preferences.edit().putString("player_identity", identity).apply();
        }
        localPlayerIdentity = identity;
        nsdManager = (NsdManager) appContext.getSystemService(Context.NSD_SERVICE);
    }

    public String getLocalPlayerIdentity() {
        return localPlayerIdentity;
    }

    private static boolean validPlayerIdentity(String identity) {
        return identity != null && identity.matches("[0-9a-f]{32}");
    }

    public void setContentFingerprint(String fingerprint) {
        // Fail closed: a calculation error must never masquerade as a valid empty-mod set.
        contentFingerprint = validFingerprint(fingerprint)
                ? fingerprint.toLowerCase(Locale.ROOT) : "";
    }

    private static boolean validFingerprint(String fingerprint) {
        return fingerprint != null && fingerprint.matches("[0-9a-f]{64}");
    }

    /**
     * Android NSD exposes TXT attributes as byte arrays, not Strings.
     * Bound and decode them explicitly so malformed advertisements fail closed.
     */
    private static String readNsdAttribute(NsdServiceInfo service, String key) {
        if (service == null || key == null) return "";
        Map<String, byte[]> attributes = service.getAttributes();
        if (attributes == null) return "";
        byte[] value = attributes.get(key);
        if (value == null || value.length == 0 || value.length > 128) return "";
        return new String(value, StandardCharsets.UTF_8).trim();
    }

    public boolean isConnected() {
        return connected && !closed;
    }

    public boolean isHosting() {
        return hosting && isConnected();
    }

    public int getPlayerCount() {
        return hosting ? peers.size() + 1 : Math.max(1, playerNames.size());
    }

    public void startHost(String nickname, Listener callback) {
        startHost(nickname, 0x4D464445L, WorldManager.SURVIVAL, false, false,
                false, 2, true, callback);
    }

    public void startHost(String nickname, long worldSeed, int gameMode, boolean allowCheats,
                          boolean starterChest, boolean flatWorld, int difficulty,
                          boolean generateStructures, Listener callback) {
        stopDiscovery();
        stopSession();
        listener = callback;
        playerName = safeField(nickname, "Jugador");
        hosting = true;
        connected = false;
        localPlayerId = 0;
        playerNames.clear();
        playerNames.put(0, playerName);
        advertisedWorldSeed = worldSeed;
        advertisedGameMode = Math.max(WorldManager.SURVIVAL, Math.min(WorldManager.ADVENTURE, gameMode));
        advertisedAllowCheats = allowCheats;
        advertisedStarterChest = starterChest;
        advertisedFlatWorld = flatWorld;
        advertisedDifficulty = Math.max(0, Math.min(3, difficulty));
        advertisedGenerateStructures = generateStructures;
        remotePlayers.clear();
        inboundBlockEdits.clear();
        postStatus("Preparando partida local…");

        io.execute(() -> {
            try {
                ServerSocket server = new ServerSocket();
                server.setReuseAddress(true);
                server.bind(new InetSocketAddress(0));
                serverSocket = server;
                connected = true;
                io.execute(() -> acceptLoop(server));

                NsdServiceInfo service = new NsdServiceInfo();
                advertisedName = "Minefade-" + playerName.replace(' ', '-');
                service.setServiceName(advertisedName);
                service.setServiceType(SERVICE_TYPE);
                service.setPort(server.getLocalPort());
                service.setAttribute("protocol", String.valueOf(PROTOCOL_VERSION));
                service.setAttribute("content", contentFingerprint);
                service.setAttribute("seed", Long.toString(advertisedWorldSeed));
                service.setAttribute("mode", Integer.toString(advertisedGameMode));
                service.setAttribute("cheats", Boolean.toString(advertisedAllowCheats));
                service.setAttribute("chest", Boolean.toString(advertisedStarterChest));
                service.setAttribute("flat", Boolean.toString(advertisedFlatWorld));
                service.setAttribute("difficulty", Integer.toString(advertisedDifficulty));
                service.setAttribute("structures", Boolean.toString(advertisedGenerateStructures));
                NsdManager.RegistrationListener registration = new NsdManager.RegistrationListener() {
                    @Override public void onRegistrationFailed(NsdServiceInfo info, int errorCode) {
                        Log.e(TAG, "NSD registration failed: " + errorCode);
                        stopSession();
                        postStatus("No se pudo publicar la partida en la red local (" + errorCode + ").");
                        postDisconnected("No se pudo anunciar la partida.");
                    }
                    @Override public void onServiceRegistered(NsdServiceInfo info) {
                        advertisedName = info.getServiceName();
                        postStatus("Partida creada · esperando jugadores en LOCAL");
                        Listener current = listener;
                        if (current != null) main.post(() -> current.onConnected(0));
                    }
                    @Override public void onServiceUnregistered(NsdServiceInfo info) {
                        postStatus("Partida local cerrada.");
                    }
                    @Override public void onUnregistrationFailed(NsdServiceInfo info, int errorCode) {
                        Log.w(TAG, "NSD unregister failed: " + errorCode);
                    }
                };
                registrationListener = registration;
                nsdManager.registerService(service, NsdManager.PROTOCOL_DNS_SD, registration);
            } catch (IOException | RuntimeException error) {
                Log.e(TAG, "Could not start LAN host", error);
                stopSession();
                postStatus("No se pudo crear la partida. Comprueba que ambos teléfonos estén en la misma Wi-Fi.");
                postDisconnected("Error al iniciar el servidor local.");
            }
        });
    }

    public void discover(Listener callback) {
        stopDiscovery();
        listener = callback;
        discoveredGames.clear();
        notifyGames();
        if (nsdManager == null) {
            postStatus("Este dispositivo no ofrece descubrimiento de servicios de red.");
            return;
        }

        // A resolved mDNS callback can arrive after stopDiscovery() or after a
        // newer search starts. Tie every callback to this discovery generation.
        final int discoveryEpoch = discoveryGeneration.get();
        acquireMulticastLock();
        NsdManager.DiscoveryListener discovery = new NsdManager.DiscoveryListener() {
            @Override public void onDiscoveryStarted(String type) {
                if (discoveryEpoch != discoveryGeneration.get()) return;
                postStatus("Buscando partidas cercanas…");
            }
            @Override public void onServiceFound(NsdServiceInfo service) {
                if (discoveryEpoch != discoveryGeneration.get()) return;
                if (!SERVICE_TYPE.equals(service.getServiceType())) return;
                if (advertisedName.equals(service.getServiceName())) return;
                try {
                    nsdManager.resolveService(service, new NsdManager.ResolveListener() {
                        @Override public void onResolveFailed(NsdServiceInfo info, int errorCode) {
                            if (discoveryEpoch != discoveryGeneration.get()) return;
                            Log.w(TAG, "Could not resolve " + info.getServiceName() + ": " + errorCode);
                        }
                        @Override public void onServiceResolved(NsdServiceInfo info) {
                            if (discoveryEpoch != discoveryGeneration.get()) return;
                            String protocol = readNsdAttribute(info, "protocol");
                            if (!String.valueOf(PROTOCOL_VERSION).equals(protocol)) {
                                Log.i(TAG, "Ignoring incompatible LAN protocol " + protocol);
                                return;
                            }
                            String fingerprint = readNsdAttribute(info, "content");
                            if (!validFingerprint(fingerprint)) {
                                Log.i(TAG, "Ignoring LAN game without a valid content fingerprint");
                                return;
                            }
                            if (!contentFingerprint.equals(fingerprint)) {
                                Log.i(TAG, "Ignoring LAN game with different active mods");
                                return;
                            }
                            InetAddress address = info.getHost();
                            if (address == null || info.getPort() <= 0) return;
                            long worldSeed = parseLong(readNsdAttribute(info, "seed"), 0x4D464445L);
                            int gameMode = parseInt(readNsdAttribute(info, "mode"), WorldManager.SURVIVAL);
                            boolean allowCheats = Boolean.parseBoolean(readNsdAttribute(info, "cheats"));
                            boolean starterChest = Boolean.parseBoolean(readNsdAttribute(info, "chest"));
                            boolean flatWorld = Boolean.parseBoolean(readNsdAttribute(info, "flat"));
                            int difficulty = parseInt(readNsdAttribute(info, "difficulty"), 2);
                            boolean generateStructures = !"false".equalsIgnoreCase(readNsdAttribute(info, "structures"));
                            GameInfo game = new GameInfo(info.getServiceName(), address.getHostAddress(),
                                    info.getPort(), fingerprint, worldSeed, gameMode, allowCheats,
                                    starterChest, flatWorld, difficulty, generateStructures);
                            discoveredGames.put(game.name, game);
                            notifyGames();
                        }
                    });
                } catch (RuntimeException error) {
                    if (discoveryEpoch == discoveryGeneration.get())
                        Log.w(TAG, "NSD resolve request failed", error);
                }
            }
            @Override public void onServiceLost(NsdServiceInfo service) {
                if (discoveryEpoch != discoveryGeneration.get()) return;
                discoveredGames.remove(service.getServiceName());
                notifyGames();
            }
            @Override public void onDiscoveryStopped(String type) {
                if (discoveryEpoch != discoveryGeneration.get()) return;
                Log.i(TAG, "LAN discovery stopped");
            }
            @Override public void onStartDiscoveryFailed(String type, int errorCode) {
                if (discoveryEpoch != discoveryGeneration.get()) return;
                Log.e(TAG, "Discovery start failed: " + errorCode);
                stopDiscovery();
                postStatus("No se pudo buscar partidas (" + errorCode + ").");
            }
            @Override public void onStopDiscoveryFailed(String type, int errorCode) {
                if (discoveryEpoch != discoveryGeneration.get()) return;
                Log.w(TAG, "Discovery stop failed: " + errorCode);
            }
        };
        discoveryListener = discovery;
        try {
            nsdManager.discoverServices(SERVICE_TYPE, NsdManager.PROTOCOL_DNS_SD, discovery);
        } catch (RuntimeException error) {
            Log.e(TAG, "NSD discovery failed", error);
            if (discoveryEpoch == discoveryGeneration.get()) stopDiscovery();
            postStatus("No se pudo iniciar la búsqueda de partidas.");
        }
    }

    public void join(GameInfo game, String nickname, Listener callback) {
        if (game == null) {
            postStatus("Selecciona una partida de la lista.");
            return;
        }
        if (!validFingerprint(game.contentFingerprint) ||
                !contentFingerprint.equals(game.contentFingerprint)) {
            postStatus("Los mods activos no coinciden con los de esa partida. Instala la misma versión y vuelve a buscar.");
            return;
        }
        stopDiscovery();
        stopSession();
        listener = callback;
        playerName = safeField(nickname, "Jugador");
        postStatus("Conectando con " + game.name + "…");
        io.execute(() -> {
            Socket socket = new Socket();
            try {
                socket.connect(new InetSocketAddress(game.host, game.port), 5000);
                socket.setTcpNoDelay(true);
                socket.setKeepAlive(true);
                clientSocket = socket;
                BufferedWriter writer = new BufferedWriter(
                        new OutputStreamWriter(socket.getOutputStream(), StandardCharsets.UTF_8));
                BufferedReader reader = new BufferedReader(
                        new InputStreamReader(socket.getInputStream(), StandardCharsets.UTF_8));
                clientWriter = writer;
                synchronized (clientWriteLock) {
                    writer.write("HELLO|" + PROTOCOL_VERSION + "|" + contentFingerprint + "|" + playerName
                            + "|" + localPlayerIdentity);
                    writer.newLine();
                    writer.flush();
                }
                String line;
                boolean welcomed = false;
                while (!closed && (line = reader.readLine()) != null) {
                    if (line.startsWith("WELCOME|")) {
                        String[] fields = line.split("\\|", -1);
                        if (fields.length == 5 && parseInt(fields[1], -1) == PROTOCOL_VERSION &&
                                contentFingerprint.equals(fields[4])) {
                            localPlayerId = parseInt(fields[2], -1);
                            playerNames.put(0, fields[3]);
                            connected = localPlayerId > 0;
                            welcomed = connected;
                            if (welcomed) {
                                int assigned = localPlayerId;
                                Listener current = listener;
                                main.post(() -> {
                                    postStatus("Conectado a " + game.name + " · sincronizando jugadores");
                                    if (current != null) current.onConnected(assigned);
                                });
                            }
                        }
                    } else if (welcomed) {
                        handleClientMessage(line);
                    }
                }
                if (!closed) {
                    connected = false;
                    clearRemotePlayers();
                    postDisconnected("La conexión con la partida se ha cerrado.");
                }
            } catch (IOException | RuntimeException error) {
                Log.w(TAG, "LAN join failed", error);
                if (!closed) {
                    connected = false;
                    postStatus("No se pudo conectar. Comprueba que ambos dispositivos estén en la misma Wi-Fi.");
                    postDisconnected("Conexión local fallida.");
                }
            } finally {
                closeQuietly(socket);
                if (clientSocket == socket) {
                    clientSocket = null;
                    clientWriter = null;
                }
            }
        });
    }

    private static String blockEditKey(int[] edit) {
        return edit[0] + ":" + edit[1] + ":" + edit[2];
    }

    private static String encodeBlockEdit(int[] edit) {
        return "BLOCK|" + edit[0] + "|" + edit[1] + "|" + edit[2] + "|" + edit[3];
    }

    private void recordHostBlockEdit(int[] edit) {
        if (edit == null || edit.length < 4) return;
        synchronized (hostBlockJournalLock) {
            hostBlockJournal.put(blockEditKey(edit), new int[]{edit[0], edit[1], edit[2], edit[3]});
            while (hostBlockJournal.size() > MAX_HOST_BLOCK_JOURNAL) {
                Iterator<Map.Entry<String, int[]>> iterator = hostBlockJournal.entrySet().iterator();
                if (!iterator.hasNext()) break;
                iterator.next();
                iterator.remove();
            }
        }
    }

    private void sendHostBlockSnapshot(Peer peer) throws IOException {
        List<String> snapshot = new ArrayList<>();
        synchronized (hostBlockJournalLock) {
            for (int[] edit : hostBlockJournal.values()) snapshot.add(encodeBlockEdit(edit));
        }
        if (!snapshot.isEmpty()) peer.sendBatch(snapshot);
    }

    private void acceptLoop(ServerSocket server) {
        while (!closed && hosting && !server.isClosed()) {
            try {
                Socket socket = server.accept();
                socket.setTcpNoDelay(true);
                socket.setKeepAlive(true);
                if (peers.size() >= MAX_PLAYERS - 1) {
                    socket.close();
                    continue;
                }
                io.execute(() -> handlePeer(socket));
            } catch (IOException error) {
                if (!closed && !server.isClosed()) Log.w(TAG, "LAN accept failed", error);
                break;
            }
        }
    }

    private void handlePeer(Socket socket) {
        int id = -1;
        Peer peer = null;
        try {
            BufferedReader reader = new BufferedReader(
                    new InputStreamReader(socket.getInputStream(), StandardCharsets.UTF_8));
            BufferedWriter writer = new BufferedWriter(
                    new OutputStreamWriter(socket.getOutputStream(), StandardCharsets.UTF_8));
            String hello = reader.readLine();
            if (hello == null) {
                socket.close();
                return;
            }
            String[] helloFields = hello.split("\\|", -1);
            if (helloFields.length != 5 || !"HELLO".equals(helloFields[0]) ||
                    parseInt(helloFields[1], -1) != PROTOCOL_VERSION ||
                    !validPlayerIdentity(helloFields[4])) {
                writer.write("ERROR|VERSION");
                writer.newLine();
                writer.flush();
                socket.close();
                return;
            }
            if (!validFingerprint(helloFields[2]) || !contentFingerprint.equals(helloFields[2])) {
                writer.write("ERROR|CONTENT");
                writer.newLine();
                writer.flush();
                socket.close();
                return;
            }
            id = nextPlayerId.getAndIncrement();
            String name = safeField(helloFields[3], "Jugador");
            peer = new Peer(id, name, helloFields[4], socket, writer);
            peers.put(id, peer);
            playerNames.put(id, name);
            peer.send("WELCOME|" + PROTOCOL_VERSION + "|" + id + "|" + playerName + "|" + contentFingerprint);
            peer.send("PLAYER|0|" + playerName);
            for (Map.Entry<Integer, String> entry : playerNames.entrySet()) {
                if (entry.getKey() != 0 && entry.getKey() != id)
                    peer.send("PLAYER|" + entry.getKey() + "|" + entry.getValue());
            }
            // Replay retained edits before this peer starts receiving live deltas.
            sendHostBlockSnapshot(peer);
            broadcast("PLAYER|" + id + "|" + name, peer);
            postStatus("Jugador conectado: " + name + " · " + peers.size() + " conectado(s)");

            String line;
            while (!closed && (line = reader.readLine()) != null) {
                if (line.startsWith("STATE|")) {
                    RemotePlayer state = parseState(line);
                    if (state != null && state.id == id) {
                        remotePlayers.compute(id, (key, previous) -> {
                            if (previous == null) return state;
                            previous.update(state);
                            return previous;
                        });
                        broadcast(line, null);
                    }
                } else if (line.startsWith("BLOCK|")) {
                    int[] edit = parseBlock(line);
                    if (edit != null) {
                        final boolean allowed;
                        try {
                            allowed = NativeBridge.nativeCanModifyBlockForIdentity(
                                    peer.identity, edit[0], edit[2]);
                        } catch (LinkageError | RuntimeException error) {
                            Log.e(TAG, "Protection check failed; rejecting remote block edit", error);
                            peer.send("BLOCK_DENIED");
                            continue;
                        }
                        if (!allowed) {
                            peer.send("BLOCK_DENIED");
                            continue;
                        }
                        recordHostBlockEdit(edit);
                        inboundBlockEdits.offer(edit);
                        broadcast(line, peer);
                    }
                } else if (line.startsWith("CHAT|")) {
                    String message = sanitizeChat(line.substring(5));
                    if (!message.isEmpty()) {
                        String chat = "CHAT|" + id + "|" + safeField(name, "Jugador") + "|" + message;
                        broadcast(chat, peer);
                        postChatMessage(name, message);
                    }
                } else if (line.startsWith("PING|")) {
                    peer.send("PONG|" + line.substring(5));
                }
            }
        } catch (IOException | RuntimeException error) {
            if (!closed) Log.i(TAG, "Peer disconnected", error);
        } finally {
            if (id >= 0) {
                peers.remove(id);
                playerNames.remove(id);
                remotePlayers.remove(id);
                broadcast("LEAVE|" + id, null);
                postStatus("Un jugador salió · " + peers.size() + " conectado(s)");
            }
            closeQuietly(socket);
        }
    }

    private void handleClientMessage(String line) {
        if ("BLOCK_DENIED".equals(line)) {
            postChatMessage("Protección", "El anfitrión rechazó una modificación: la zona está protegida.");
        } else if (line.startsWith("CHAT|")) {
            String[] f = line.split("\\|", 4);
            if (f.length == 4) postChatMessage(f[2], f[3]);
        } else if (line.startsWith("PLAYER|")) {
            String[] f = line.split("\\|", -1);
            if (f.length >= 3) playerNames.put(parseInt(f[1], -1), f[2]);
        } else if (line.startsWith("STATE|")) {
            RemotePlayer state = parseState(line);
            if (state != null && state.id != localPlayerId) {
                remotePlayers.compute(state.id, (key, previous) -> {
                    if (previous == null) return state;
                    previous.update(state);
                    return previous;
                });
                playerNames.put(state.id, state.name);
            }
        } else if (line.startsWith("LEAVE|")) {
            int id = parseInt(line.substring(6), -1);
            remotePlayers.remove(id);
            playerNames.remove(id);
        } else if (line.startsWith("BLOCK|")) {
            int[] edit = parseBlock(line);
            if (edit != null) inboundBlockEdits.offer(edit);
        }
    }

    private void broadcast(String line, Peer excluded) {
        for (Peer peer : peers.values()) {
            if (peer == excluded) continue;
            try { peer.send(line); }
            catch (IOException error) {
                Log.w(TAG, "Could not forward LAN event to " + peer.name, error);
            }
        }
    }

    /** Sends a bounded player message to the LAN session. */
    public void sendChat(String rawMessage) {
        if (!isConnected()) return;
        String message = sanitizeChat(rawMessage);
        if (message.isEmpty()) return;
        if (hosting) {
            broadcast("CHAT|0|" + safeField(playerName, "Jugador") + "|" + message, null);
            return;
        }
        synchronized (clientWriteLock) {
            BufferedWriter writer = clientWriter;
            if (writer == null) return;
            try {
                writer.write("CHAT|" + message);
                writer.newLine();
                writer.flush();
            } catch (IOException error) {
                Log.w(TAG, "Could not send LAN chat", error);
                connected = false;
                postDisconnected("Se perdió la conexión con el servidor.");
            }
        }
    }

    private void postChatMessage(String player, String message) {
        Listener current = listener;
        if (current != null) main.post(() -> current.onChatMessage(
                safeField(player, "Jugador"), sanitizeChat(message)));
    }

    private static String sanitizeChat(String raw) {
        if (raw == null) return "";
        StringBuilder clean = new StringBuilder(Math.min(120, raw.length()));
        for (int i = 0; i < raw.length() && clean.length() < 120; ++i) {
            char c = raw.charAt(i);
            if (c == '|' || c == '\n' || c == '\r' || Character.isISOControl(c)) continue;
            clean.append(c);
        }
        return clean.toString().trim();
    }

    /** Called from the GL thread. Sends twenty movement snapshots per second. */
    public void publishLocalState(float[] state) {
        if (!isConnected() || state == null || state.length < 6) return;
        final long now = System.nanoTime();
        if (now - lastStateSentNs < STATE_INTERVAL_NS) return;
        lastStateSentNs = now;
        String line = "STATE|" + localPlayerId + "|" + playerName + "|"
                + finite(state[0]) + "|" + finite(state[1]) + "|"
                + finite(state[2]) + "|" + finite(state[3]) + "|"
                + finite(state[4]) + "|" + finite(state[5]);
        if (hosting) {
            broadcast(line, null);
        } else {
            synchronized (clientWriteLock) {
                BufferedWriter writer = clientWriter;
                if (writer == null) return;
                try {
                    writer.write(line);
                    writer.newLine();
                    writer.flush();
                } catch (IOException error) {
                    Log.w(TAG, "Could not send player state", error);
                    connected = false;
                    postDisconnected("Se perdió la conexión con el servidor.");
                }
            }
        }
    }

    /** Block edits are four integers per event: world X, Y, Z and block ID. */
    public void publishBlockEdits(int[] edits) {
        if (!isConnected() || edits == null || edits.length < 4) return;
        int count = edits.length - (edits.length % 4);
        for (int i = 0; i < count; i += 4) {
            String line = "BLOCK|" + edits[i] + "|" + edits[i + 1] + "|"
                    + edits[i + 2] + "|" + edits[i + 3];
            if (hosting) {
                recordHostBlockEdit(new int[]{edits[i], edits[i + 1], edits[i + 2], edits[i + 3]});
                broadcast(line, null);
            } else {
                synchronized (clientWriteLock) {
                    BufferedWriter writer = clientWriter;
                    if (writer == null) return;
                    try {
                        writer.write(line);
                        writer.newLine();
                        writer.flush();
                    } catch (IOException error) {
                        Log.w(TAG, "Could not send block edit", error);
                        connected = false;
                        postDisconnected("Se perdió la conexión al sincronizar el mundo.");
                        return;
                    }
                }
            }
        }
    }

    /** Flattened [x,y,z,yaw] values, excluding this device's own avatar. */
    public float[] getRemotePlayerSnapshot() {
        List<RemotePlayer> snapshot = new ArrayList<>(remotePlayers.values());
        if (snapshot.isEmpty()) return new float[0];
        int count = Math.min(snapshot.size(), MAX_PLAYERS - 1);
        float[] result = new float[count * 6];
        int index = 0;
        final long nowNs = System.nanoTime();
        for (RemotePlayer player : snapshot) {
            if (index >= result.length) break;
            float[] pose = player.sample(nowNs);
            result[index++] = pose[0];
            result[index++] = pose[1];
            result[index++] = pose[2];
            result[index++] = pose[3];
            result[index++] = pose[4];
            result[index++] = pose[5];
        }
        return result;
    }

    /** Drain authoritative block edits received from other LAN peers. */
    public int[] drainRemoteBlockEdits() {
        if (inboundBlockEdits.isEmpty()) return new int[0];
        List<int[]> values = new ArrayList<>();
        int[] next;
        while ((next = inboundBlockEdits.poll()) != null) values.add(next);
        int[] result = new int[values.size() * 4];
        int offset = 0;
        for (int[] edit : values) {
            System.arraycopy(edit, 0, result, offset, 4);
            offset += 4;
        }
        return result;
    }

    private RemotePlayer parseState(String line) {
        String[] fields = line.split("\\|", -1);
        if (fields.length != 9) return null;
        try {
            int id = Integer.parseInt(fields[1]);
            String name = safeField(fields[2], "Jugador");
            float x = Float.parseFloat(fields[3]);
            float y = Float.parseFloat(fields[4]);
            float z = Float.parseFloat(fields[5]);
            float yaw = Float.parseFloat(fields[6]);
            float moveX = Float.parseFloat(fields[7]);
            float moveY = Float.parseFloat(fields[8]);
            if (!NativeBridge.nativeValidateLanState(id, x, y, z, yaw, moveX, moveY)) {
                return null;
            }
            return new RemotePlayer(id, name, x, y, z, yaw, moveX, moveY);
        } catch (NumberFormatException error) {
            return null;
        }
    }

    private int[] parseBlock(String line) {
        String[] fields = line.split("\\|", -1);
        if (fields.length != 5) return null;
        try {
            int x = Integer.parseInt(fields[1]);
            int y = Integer.parseInt(fields[2]);
            int z = Integer.parseInt(fields[3]);
            int blockId = Integer.parseInt(fields[4]);
            if (!NativeBridge.nativeValidateLanBlock(x, y, z, blockId)) return null;
            return new int[]{x, y, z, blockId};
        } catch (NumberFormatException error) {
            return null;
        }
    }

    private static String safeField(String value, String fallback) {
        if (value == null) return fallback;
        String cleaned = value.replace('|', ' ').replace('\n', ' ').replace('\r', ' ').trim();
        if (cleaned.isEmpty()) return fallback;
        if (cleaned.length() > 20) cleaned = cleaned.substring(0, 20);
        return cleaned;
    }

    private static String finite(float value) {
        return Float.isFinite(value) ? Float.toString(value) : "0";
    }

    private static long parseLong(String value, long fallback) {
        try { return Long.parseLong(value); }
        catch (NumberFormatException ignored) { return fallback; }
    }

    private static int parseInt(String value, int fallback) {
        try { return Integer.parseInt(value); }
        catch (NumberFormatException ignored) { return fallback; }
    }

    private void acquireMulticastLock() {
        if (multicastLock != null && multicastLock.isHeld()) return;
        try {
            WifiManager manager = (WifiManager) appContext.getSystemService(Context.WIFI_SERVICE);
            if (manager != null) {
                multicastLock = manager.createMulticastLock("minefade-lan-discovery");
                multicastLock.setReferenceCounted(false);
                multicastLock.acquire();
            }
        } catch (RuntimeException error) {
            Log.w(TAG, "Could not acquire Wi-Fi multicast lock", error);
        }
    }

    private void releaseMulticastLock() {
        try {
            if (multicastLock != null && multicastLock.isHeld()) multicastLock.release();
        } catch (RuntimeException ignored) { }
        multicastLock = null;
    }

    private void stopDiscovery() {
        // Invalidate outstanding NSD/resolve callbacks before releasing resources.
        discoveryGeneration.incrementAndGet();
        NsdManager.DiscoveryListener current = discoveryListener;
        discoveryListener = null;
        if (current != null && nsdManager != null) {
            try { nsdManager.stopServiceDiscovery(current); }
            catch (RuntimeException error) { Log.w(TAG, "Stop discovery failed", error); }
        }
        releaseMulticastLock();
    }

    private void stopSession() {
        connected = false;
        hosting = false;
        localPlayerId = -1;
        NsdManager.RegistrationListener registration = registrationListener;
        registrationListener = null;
        if (registration != null && nsdManager != null) {
            try { nsdManager.unregisterService(registration); }
            catch (RuntimeException error) { Log.w(TAG, "Unregister service failed", error); }
        }
        ServerSocket server = serverSocket;
        serverSocket = null;
        closeQuietly(server);
        Socket client = clientSocket;
        clientSocket = null;
        closeQuietly(client);
        clientWriter = null;
        for (Peer peer : peers.values()) peer.close();
        peers.clear();
        playerNames.clear();
        remotePlayers.clear();
        inboundBlockEdits.clear();
        synchronized (hostBlockJournalLock) { hostBlockJournal.clear(); }
        releaseMulticastLock();
    }

    private void clearRemotePlayers() {
        remotePlayers.clear();
        playerNames.clear();
    }

    private void notifyGames() {
        Listener current = listener;
        if (current == null) return;
        final int discoveryEpoch = discoveryGeneration.get();
        List<GameInfo> snapshot = new ArrayList<>(discoveredGames.values());
        Collections.sort(snapshot, (a, b) -> a.name.compareToIgnoreCase(b.name));
        main.post(() -> {
            if (discoveryEpoch != discoveryGeneration.get()) return;
            Listener latest = listener;
            if (latest != null) latest.onGamesChanged(snapshot);
        });
    }

    private void postStatus(String status) {
        main.post(() -> {
            Listener current = listener;
            if (current != null) current.onStatus(status);
        });
    }

    private void postDisconnected(String reason) {
        main.post(() -> {
            Listener current = listener;
            if (current != null) current.onDisconnected(reason);
        });
    }

    private static void closeQuietly(Closeable closeable) {
        if (closeable == null) return;
        try { closeable.close(); } catch (IOException ignored) { }
    }

    @Override public void close() {
        closed = true;
        stopDiscovery();
        stopSession();
        io.shutdownNow();
    }
}
