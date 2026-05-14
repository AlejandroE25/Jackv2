#!/bin/bash
# Helper script to run audio → Parakeet integration test

echo "=== JACK Audio → Parakeet Integration Test ==="
echo ""
echo "This script will open TWO terminal windows:"
echo "  1. Parakeet STT peer (Python)"
echo "  2. Audio capture test (C++)"
echo ""
echo "Speak into your microphone and you'll see transcriptions appear!"
echo ""
echo "Press Enter to continue..."
read

# Build the test program
echo "Building test program..."
cmake --build build --target test-audio-to-parakeet

# Start Parakeet peer in background
echo "Starting Parakeet peer..."
cd peers/parakeet
python3 main.py --socket /tmp/jack_parakeet_test.sock &
PARAKEET_PID=$!
cd ../..

# Give it a moment to start
sleep 2

# Run the audio capture test
echo "Starting audio capture test..."
./build/core/test-audio-to-parakeet

# Cleanup
echo "Stopping Parakeet peer..."
kill $PARAKEET_PID 2>/dev/null
wait $PARAKEET_PID 2>/dev/null

echo "Done!"
