namespace Sandbox
{
    public class Component
    {
        protected virtual void OnAwake() { }
        protected virtual void OnStart() { }
        protected virtual void OnEnabled() { }
        protected virtual void OnUpdate() { }
        protected virtual void OnFixedUpdate() { }
        protected virtual void OnDisabled() { }
        protected virtual void OnDestroy() { }
    }

    public sealed class PropertyAttribute : System.Attribute { }

    public static class Log
    {
        public static void Info(string s) => System.Console.WriteLine("LOG: " + s);
    }
}
