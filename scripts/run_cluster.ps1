# Starts the 4-node cluster in WSL2 background
wsl bash -c "cd /mnt/d/2.MyProjects/distributed-tx-kv && pkill -f kv_node || true; rm -f logs/*.log logs/*.wal snapshots/*.log; for i in 0 1 2 3; do nohup ./kv_node --id \$i --ports 9001,9002,9003,9004 > /dev/null 2>&1 & done; sleep 1; ./kv_client 9001 PING; ./kv_client 9002 PING; ./kv_client 9003 PING; ./kv_client 9004 PING"
