"""Speech-to-Text engine using NVIDIA Parakeet."""

import logging
import numpy as np

logger = logging.getLogger(__name__)


class STTEngine:
    """Parakeet STT model wrapper."""

    def __init__(self, model_name: str = "nvidia/parakeet-tdt-1.1b"):
        self.model_name = model_name
        self.model = None
        logger.info(f"STT Engine initializing with model: {model_name}")

    def load_model(self):
        """Load the Parakeet model.

        Note: This is a placeholder. Full Parakeet integration requires:
        - nemo_toolkit[asr]
        - GPU/CPU device selection
        - Model download/caching
        """
        logger.info("Loading Parakeet model...")

        try:
            # TODO: Actual Parakeet model loading
            # from nemo.collections.asr.models import EncDecCTCModel
            # self.model = EncDecCTCModel.from_pretrained(self.model_name)

            # For now, use a placeholder
            self.model = "stub"
            logger.info("Model loaded successfully (stub mode)")
            return True

        except Exception as e:
            logger.error(f"Failed to load model: {e}")
            return False

    def transcribe(self, audio: np.ndarray, sample_rate: int = 16000) -> str:
        """Transcribe audio to text.

        Args:
            audio: Audio samples as int16 numpy array
            sample_rate: Audio sample rate in Hz

        Returns:
            Transcribed text
        """
        if self.model is None:
            logger.error("Model not loaded")
            return ""

        try:
            # TODO: Actual Parakeet transcription
            # # Convert int16 to float32 normalized to [-1, 1]
            # audio_float = audio.astype(np.float32) / 32768.0
            #
            # # Parakeet expects input as [batch, time]
            # transcriptions = self.model.transcribe([audio_float])
            # text = transcriptions[0]

            # Placeholder implementation
            logger.debug(f"Transcribing {len(audio)} samples at {sample_rate}Hz")

            # For testing: return a placeholder
            duration_sec = len(audio) / sample_rate
            text = f"[Parakeet stub] Audio detected: {duration_sec:.2f}s, {len(audio)} samples"

            logger.info(f"Transcription: {text}")
            return text

        except Exception as e:
            logger.error(f"Transcription failed: {e}", exc_info=True)
            return ""

    def transcribe_bytes(self, audio_bytes: bytes, sample_rate: int = 16000) -> str:
        """Transcribe audio from raw bytes (int16 little-endian).

        Args:
            audio_bytes: Raw audio bytes (int16 PCM)
            sample_rate: Audio sample rate in Hz

        Returns:
            Transcribed text
        """
        # Convert bytes to numpy int16 array
        audio = np.frombuffer(audio_bytes, dtype=np.int16)
        return self.transcribe(audio, sample_rate)
