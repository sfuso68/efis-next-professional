import http.client
import json
import threading
import unittest
from http.server import ThreadingHTTPServer

import fuel_event_hub as hub_module


class _NoAuthHub:
    """Hub minimo: nessuna richiesta deve arrivare fino all'autenticazione."""

    def __init__(self):
        self.auth_calls = 0

    def authorized(self, source, token):
        self.auth_calls += 1
        return False


class FuelEventHubLimitTests(unittest.TestCase):
    def setUp(self):
        self.hub = _NoAuthHub()
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), hub_module.handler(self.hub))
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()

    def _post(self, length_header, body=b""):
        connection = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=5)
        connection.putrequest("POST", "/v1/events")
        connection.putheader("Content-Length", length_header)
        connection.endheaders()
        if body:
            connection.send(body)
        response = connection.getresponse()
        payload = json.loads(response.read() or b"{}")
        connection.close()
        return response.status, payload

    def test_rejects_negative_content_length_without_reading(self):
        status, payload = self._post("-1")
        self.assertEqual(status, 400)
        self.assertIn("invalid_content_length", payload.get("detail", ""))
        self.assertEqual(self.hub.auth_calls, 0)

    def test_rejects_oversized_and_empty_bodies(self):
        for header in ("0", "65537"):
            status, payload = self._post(header)
            self.assertEqual(status, 400, header)
            self.assertIn("invalid_content_length", payload.get("detail", ""))
        self.assertEqual(self.hub.auth_calls, 0)

    def test_valid_length_reaches_authentication(self):
        body = json.dumps({"source": "ems", "event": {}}).encode()
        status, _ = self._post(str(len(body)), body)
        self.assertEqual(status, 401)
        self.assertEqual(self.hub.auth_calls, 1)


if __name__ == "__main__":
    unittest.main()
