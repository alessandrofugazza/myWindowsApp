document.getElementById("save").addEventListener("click", async () => {
  const token = document.getElementById("token").value.trim();
  if (!/^[a-f0-9]{64}$/.test(token)) {
    document.getElementById("status").textContent = "Enter the 64-character pairing code.";
    return;
  }
  await chrome.storage.local.set({ token });
  document.getElementById("token").value = "";
  document.getElementById("status").textContent = "Saved. Keep Chrome running while using the app.";
  await chrome.runtime.sendMessage({ type: "start" });
});
