# Speech at home

The Echo can send your voice to a computer of your own instead of to OpenAI or Gemini. What you say is then turned into words at
home, and only the words go to the AI you asked. The Echo itself is too slow for it; an old PC is enough.

On a Linux PC with 3 GB of disk and 2 GB of memory to spare (no graphics card needed):

```
sudo helper/install.sh
```

It prints an address. On the Echo's **AI** page, under **Listening › Change…**, put it into **Address**, write
`parakeet` as the model, save, and press **Test**. The same address works for **Speaking**, with the voice `hfc_female`
or `ryan`.

| On an i7-3770T from 2012 | Time |
|---|---|
| A spoken question into words | about 0.6 s |
| A sentence into speech | about 0.2 s |

- **Languages.** Listening finds out by itself which of 25 European languages it hears. The two voices speak English.
- **Private.** Nothing is kept, the log has no words in it, and the service cannot reach the internet: systemd lets it
  talk to the home network only. The sound crosses your own network unencrypted, and anybody on it can use the service.
- **When the PC is off** the Echo says that it cannot reach the speech recognition. Add a second service on the AI page
  if you would rather have one stand in; your voice then goes there while the PC is off.
- **Update** it by running the same command again, and take it away with `sudo helper/install.sh remove`.

Listening is NVIDIA's [Parakeet](https://huggingface.co/nvidia/parakeet-tdt-0.6b-v3) (CC BY 4.0) through
[onnx-asr](https://github.com/istupakov/onnx-asr), speaking is [Piper](https://github.com/OHF-Voice/piper1-gpl)
(GPL 3.0). The installer downloads them from their own pages.
