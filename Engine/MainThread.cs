using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using Serilog;

namespace UtauTrack {
    /// <summary>OpenUtau expects one "UI" thread for everything that touches the document. Here it is the thread that calls Run.</summary>
    sealed class MainThread : TaskScheduler {
        readonly BlockingCollection<Action> queue = new BlockingCollection<Action>();
        readonly Thread thread = Thread.CurrentThread;

        public void Post(Action action) => queue.Add(action);

        public void Run() {
            foreach (var action in queue.GetConsumingEnumerable()) {
                try {
                    action();
                } catch (Exception e) {
                    Log.Error(e, "On the main thread");
                }
            }
        }

        protected override void QueueTask(Task task) => queue.Add(() => TryExecuteTask(task));
        protected override bool TryExecuteTaskInline(Task task, bool queued) => !queued && Thread.CurrentThread == thread && TryExecuteTask(task);
        protected override IEnumerable<Task> GetScheduledTasks() => Array.Empty<Task>();
    }
}
