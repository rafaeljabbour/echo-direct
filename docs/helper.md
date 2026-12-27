# Speech at home

The Echo can send your voice to a computer of your own instead of to OpenAI or Gemini. Then only the words go to the AI you asked. An old PC is enough.

1. On a Linux PC with 3 GB of disk and 2 GB of memory to spare (no graphics card needed), in the Echo Direct folder
   (`~/echo-direct` on the PC you installed from):

   ```
   sudo helper/install.sh
   ```

   It prints an address.
2. On the Echo's **AI** page, under **Listening › Change…**, put it into **Address**, write `parakeet` as the model, save, and press **Test**.
3. The same address works for **Speaking**, with the voice `hfc_female` or `ryan`.

A question becomes words in about 0.6 seconds, a sentence speech in about 0.2 (on an i7-3770T from 2012).

- **Languages.** It hears 25 European languages and finds out by itself which. The two voices speak English.
- **Private.** Nothing is kept, the log has no words in it, and the service cannot reach the internet. But the sound crosses your own network unencrypted, and anybody on it can use the service.
- **When the PC is off** the Echo cannot hear you. Add a [backup](direct.md#setting-it-up) if you want one; your voice then goes there meanwhile.
- **Update** it with the same command. **Remove** it with `sudo helper/install.sh remove`.

Listening is NVIDIA's [Parakeet](https://huggingface.co/nvidia/parakeet-tdt-0.6b-v3) (CC BY 4.0) through
[onnx-asr](https://github.com/istupakov/onnx-asr), speaking is [Piper](https://github.com/OHF-Voice/piper1-gpl)
(GPL 3.0). The installer downloads them from their own pages.
