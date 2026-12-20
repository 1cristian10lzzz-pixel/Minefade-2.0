#!/usr/bin/env python3
"""Regression checks for bounded LAN world-change replay after reconnect."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "app/src/main/java/com/minefade/nativeengine/LanMultiplayerService.java").read_text(encoding="utf-8")


def method_body(start: str, end: str) -> str:
    first = SOURCE.index(start)
    last = SOURCE.index(end, first)
    return SOURCE[first:last]


def test_host_retains_bounded_latest_block_state_for_reconnecting_clients():
    assert "MAX_HOST_BLOCK_JOURNAL = 16384" in SOURCE
    assert "LinkedHashMap<String, int[]> hostBlockJournal" in SOURCE
    assert "hostBlockJournal.put(blockEditKey(edit)" in SOURCE
    assert "while (hostBlockJournal.size() > MAX_HOST_BLOCK_JOURNAL)" in SOURCE
    assert "iterator.remove();" in SOURCE


def test_joining_peer_receives_snapshot_before_live_state_loop():
    peer = method_body("private void handlePeer(Socket socket)", "private void handleClientMessage(")
    assert "sendHostBlockSnapshot(peer);" in peer
    assert peer.index("sendHostBlockSnapshot(peer);") < peer.index("while (!closed && (line = reader.readLine()) != null)")
    snapshot = method_body("private void sendHostBlockSnapshot(Peer peer)", "private void acceptLoop(")
    assert "hostBlockJournal.values()" in snapshot
    assert "peer.sendBatch(snapshot)" in snapshot
    assert 'return "BLOCK|" + edit[0]' in SOURCE


def test_local_and_remote_host_edits_both_update_journal_and_stop_clears_it():
    peer = method_body("private void handlePeer(Socket socket)", "private void handleClientMessage(")
    publish = method_body("public void publishBlockEdits(int[] edits)", "public float[] getRemotePlayerSnapshot()")
    stop = method_body("private void stopSession()", "private void clearRemotePlayers()")
    assert "recordHostBlockEdit(edit);" in peer
    assert "recordHostBlockEdit(new int[]{edits[i], edits[i + 1], edits[i + 2], edits[i + 3]});" in publish
    assert "hostBlockJournal.clear()" in stop


def test_peer_departure_removes_avatar_from_client_snapshot():
    client = method_body("private void handleClientMessage(String line)", "private void broadcast(")
    assert 'line.startsWith("LEAVE|")' in client
    leave = client[client.index('line.startsWith("LEAVE|")'):]
    assert "remotePlayers.remove(id);" in leave
    assert "playerNames.remove(id);" in leave
    snapshot = method_body("public float[] getRemotePlayerSnapshot()", "public int[] drainRemoteBlockEdits()")
    assert "new ArrayList<>(remotePlayers.values())" in snapshot
    cleanup = method_body("private void handlePeer(Socket socket)", "private void handleClientMessage(")
    assert "remotePlayers.remove(id);" in cleanup
    assert 'broadcast("LEAVE|" + id, null);' in cleanup


def test_new_host_session_does_not_replay_a_previous_world_journal():
    stop = method_body("private void stopSession()", "private void clearRemotePlayers()")
    assert "hostBlockJournal.clear()" in stop
    assert "inboundBlockEdits.clear()" in stop
