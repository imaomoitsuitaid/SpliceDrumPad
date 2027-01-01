using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;

namespace UtauTrack {
    /// <summary>
    /// The connection to the plug-in. A frame: int32 length of what follows, one byte kind, content (little endian).
    /// 'J' = JSON. 'A' = audio: uint64 hash, float32 samples (mono, 44.1 kHz).
    /// The plug-in listens, the engine connects and gives back the token from its command line first.
    /// </summary>
    sealed class Link {
        readonly NetworkStream stream;
        readonly object writing = new object();

        public Link(int port, string token) {
            var client = new TcpClient();
            client.Connect(IPAddress.Loopback, port);
            client.NoDelay = true;
            stream = client.GetStream();
            Send(new { type = "hello", token });
        }

        public void Send(object message) => Frame((byte)'J', JsonSerializer.SerializeToUtf8Bytes(message));

        public void SendAudio(ulong hash, float[] samples) {
            var content = new byte[8 + samples.Length * 4];
            BitConverter.TryWriteBytes(content, hash);
            Buffer.BlockCopy(samples, 0, content, 8, samples.Length * 4);
            Frame((byte)'A', content);
        }

        void Frame(byte kind, byte[] content) {
            var head = new byte[5];
            BitConverter.TryWriteBytes(head, content.Length + 1);
            head[4] = kind;
            lock (writing) {
                stream.Write(head);
                stream.Write(content);
            }
        }

        /// <summary>The next JSON message; null when the plug-in is gone.</summary>
        public JsonDocument? Receive() {
            try {
                var head = new byte[5];
                stream.ReadExactly(head);
                int length = BitConverter.ToInt32(head) - 1;
                if (length < 0 || length > 64 << 20) return null;
                var content = new byte[length];
                stream.ReadExactly(content);
                return JsonDocument.Parse(content);
            } catch (IOException) {
                return null;
            }
        }
    }
}
