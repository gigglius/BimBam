using UnityEngine;
using UnityEngine.XR;

namespace BimBam.XR
{
    /// <summary>
    /// Runtime diagnostics for the first Quest OpenXR milestone.
    /// Attach to a GameObject in the startup scene. The XR provider drives
    /// the tracked camera; this component only reports device/runtime state.
    /// </summary>
    public sealed class BimBamXRStatus : MonoBehaviour
    {
        [SerializeField] private float logIntervalSeconds = 5f;

        private float nextLogTime;
        private InputDevice head;
        private InputDevice leftController;
        private InputDevice rightController;

        private void Start()
        {
            RefreshDevices();
            Debug.Log("[BimBamXR] Startup diagnostics active. " +
                      "Confirm Android OpenXR is enabled in XR Plug-in Management.");
        }

        private void Update()
        {
            if (Time.unscaledTime < nextLogTime)
                return;

            nextLogTime = Time.unscaledTime + Mathf.Max(1f, logIntervalSeconds);
            RefreshDevices();
            LogDevice("Head", head);
            LogDevice("LeftController", leftController);
            LogDevice("RightController", rightController);
        }

        private void RefreshDevices()
        {
            head = InputDevices.GetDeviceAtXRNode(XRNode.Head);
            leftController = InputDevices.GetDeviceAtXRNode(XRNode.LeftHand);
            rightController = InputDevices.GetDeviceAtXRNode(XRNode.RightHand);
        }

        private static void LogDevice(string label, InputDevice device)
        {
            if (!device.isValid)
            {
                Debug.Log($"[BimBamXR] {label}: not available");
                return;
            }

            var tracking = device.TryGetFeatureValue(CommonUsages.isTracked, out bool isTracked)
                ? isTracked.ToString()
                : "unknown";

            Debug.Log($"[BimBamXR] {label}: name='{device.name}', " +
                      $"valid={device.isValid}, tracked={tracking}, " +
                      $"characteristics={device.characteristics}");
        }
    }
}
